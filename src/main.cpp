/*
 * StickMan K8 Compatible - firmware entry point.
 *
 * ESP32-C3 + IR receiver + WS2812 strip (FastLED).
 * Receives K8 remote IR commands (NEC) and renders the matching colour /
 * pattern.  The behaviour is adapted from the original Attiny K8 firmware
 * (ReceiveIRLRemoteForAttiny, branch master):
 *
 *   - solid colours, fade, rgbstrobe, rainbow, demo
 *   - two-colour strobes (halfstrobe, bgstrobe, grstrobe, extra2/3/4)
 *   - strobeplus: three-way strobe, pair cycles on every press
 *   - extra1: toggle 'flashy' strobe of the current solid colour
 *   - next / previous: strobe speed -/+ (5..500 ms in 20 ms steps)
 *   - on / off: record and play back a sequence (EEPROM), off also clears
 *
 * No WiFi, no OTA, no web server.
 */

#include "Globals.h"
#include "K8Remote.h"
#include "K8Colours.h"

// No WiFi/networking headers: the radio is never initialised on this build.
#include <string.h>
#include <esp_system.h>

// ----------------------------------------------------------------------------
// Globals
// ----------------------------------------------------------------------------
CRGB leds[NUM_LEDS];

// ----------------------------------------------------------------------------
// Controller state
// ----------------------------------------------------------------------------
static K8Signal inSignal    = SIG_BLUE;  // signal currently being displayed
static K8Signal prevSignal  = SIG_BLUE;  // last display signal (diagnostics)
static K8Signal solidSignal = SIG_BLUE;  // last solid-colour signal
static CRGB     solidColour = CRGB::Blue;// last solid colour (for flashy)

static bool flashy        = false;  // extra1: strobe the solid colour on/off
static bool flashThreeWay = false;  // strobeplus: colour1-off-colour2-off
static K8Signal oneSignal = SIG_RED;   // three-way colour A
static K8Signal twoSignal = SIG_BLUE;  // three-way colour B
static uint8_t  plusWay     = 0;       // 0..3 step within the three-way strobe
static uint8_t  strobePlusOptions = 0;
static const uint8_t strobePlusOptionsMax = 5;

static bool          ledState       = false;
static unsigned long previousMillis = 0;
static unsigned long interval       = 125; // strobe speed, 5..500 ms

// Runtime brightness: 8 levels, default level 4 (half), never below 20.
// BRT+ / BRT- (Chinese) and Next / Previous (K8) change brightness while a
// steady colour is shown, and change the animation speed while flashing.
static const uint8_t brightnessLevels[8] = {20, 54, 87, 121, 154, 188, 221, 255};
static uint8_t brightnessIndex = 3;   // 0-based -> level 4 = 121
static uint8_t brightness      = brightnessLevels[3];

static bool isAnimating() {
    if (flashy || flashThreeWay) return true;
    const K8ColourEntry* e = k8EntryForSignal(inSignal);
    if (!e) return false;
    switch (e->pattern) {
        case K8_PATTERN_SOLID:
        case K8_PATTERN_OFF:
        case K8_PATTERN_ACTION:
            return false;
        default:
            return true;
    }
}

static void brightnessStep(int8_t direction) {
    int next = (int)brightnessIndex + direction;
    if (next < 0) next = 0;
    if (next > 7) next = 7;
    if (next == brightnessIndex) return;

    brightnessIndex = (uint8_t)next;
    brightness      = brightnessLevels[brightnessIndex];
    FastLED.setBrightness(brightness);
    FastLED.show();   // re-latch the current frame at the new brightness

    DBG_PRINT(F("[BRI] level="));
    DBG_PRINT(brightnessIndex + 1);
    DBG_PRINT(F(" value="));
    DBG_PRINTLN(brightness);
}

// ----------------------------------------------------------------------------
// EEPROM-backed record / playback (on / off buttons)
// ----------------------------------------------------------------------------
#if ENABLE_RECORDING
#include <EEPROM.h>

#define EEPROM_SIZE     512
#define MAX_REC_EVENTS  50

struct RecEvent {
    uint32_t t;     // milliseconds since recording started
    uint8_t  sig;   // K8 signal (NEC command byte)
    uint8_t  flash; // flashy flag at the time of recording
};

static RecEvent recEvents[MAX_REC_EVENTS];
static uint8_t  recCount  = 0;
static bool     recording = false;
static bool     playing   = false;
static uint32_t recStart  = 0;
static uint8_t  playIndex = 0;
static uint32_t playStart = 0;

static void eepromSaveRecording() {
    EEPROM.write(0, recCount);
    for (uint8_t i = 0; i < recCount; i++) {
        uint16_t base = 1 + (uint16_t)i * 6;
        EEPROM.put(base, recEvents[i].t);
        EEPROM.write(base + 4, recEvents[i].sig);
        EEPROM.write(base + 5, recEvents[i].flash);
    }
    EEPROM.commit();
    DBG_PRINT(F("[REC] saved "));
    DBG_PRINT(recCount);
    DBG_PRINTLN(F(" events"));
}

static void eepromLoadRecording() {
    uint8_t count = EEPROM.read(0);
    if (count > MAX_REC_EVENTS) count = 0;
    recCount = count;
    for (uint8_t i = 0; i < recCount; i++) {
        uint16_t base = 1 + (uint16_t)i * 6;
        EEPROM.get(base, recEvents[i].t);
        recEvents[i].sig   = EEPROM.read(base + 4);
        recEvents[i].flash = EEPROM.read(base + 5);
    }
    DBG_PRINT(F("[REC] loaded "));
    DBG_PRINT(recCount);
    DBG_PRINTLN(F(" events"));
}

static void recordEvent(K8Signal s) {
    if (!recording) return;
    // on / off and extra1 are transport controls - never recorded.
    if (s == SIG_ON || s == SIG_OFF || s == SIG_EXTRA1) return;
    if (recCount >= MAX_REC_EVENTS) return;
    recEvents[recCount].t     = millis() - recStart;
    recEvents[recCount].sig   = (uint8_t)s;
    recEvents[recCount].flash = flashy ? 1 : 0;
    recCount++;
}

// Map the currently selected three-way pair to an equivalent two-colour
// signal, so the pair on screen can seed a recording.
static K8Signal pairSignalForOption(uint8_t option) {
    switch (option) {
        case 0:  return SIG_STROBEPLUS; // red - blue
        case 1:  return SIG_BGSTROBE;   // blue - green
        case 2:  return SIG_GRSTROBE;   // green - red
        case 3:  return SIG_EXTRA2;     // cyan - magenta
        case 4:  return SIG_EXTRA3;     // magenta - yellow
        default: return SIG_EXTRA4;     // yellow - cyan
    }
}

static void startRecording() {
    recCount = 0;

    // Seed the recording with whatever is on screen right now at t = 0, so
    // playback starts with the current pattern instead of a dark gap.
    uint8_t  seedFlags = 0;
    K8Signal seedSig   = inSignal;

    if (flashThreeWay) {
        // strobePlusOptions points at the *next* pair; the active one is -1.
        uint8_t active = (uint8_t)((strobePlusOptions + strobePlusOptionsMax) %
                                   (strobePlusOptionsMax + 1));
        seedSig = pairSignalForOption(active);
    } else if (flashy) {
        seedSig   = solidSignal;
        seedFlags = 1;             // restore the flashing state
    }

    recEvents[recCount].t     = 0;
    recEvents[recCount].sig   = (uint8_t)seedSig;
    recEvents[recCount].flash = seedFlags;
    recCount++;

    recStart  = millis();
    recording = true;
    playing   = false;

    DBG_PRINT(F("[REC] start, seed="));
    DBG_PRINT(k8SignalName(seedSig));
    if (seedFlags) DBG_PRINT(F(" (flashing)"));
    DBG_PRINTLN();
}

static void startPlayback() {
    if (recording) {
        recording = false;
        eepromSaveRecording();
    }
    if (recCount == 0) {
        DBG_PRINTLN(F("[PLAY] nothing recorded"));
        return;
    }
    playing   = true;
    playIndex = 0;
    playStart = millis();
    DBG_PRINTLN(F("[PLAY] start"));
}

// Apply a recorded event without re-recording or stopping playback.
static void applyRecorded(const RecEvent& e) {
    K8Signal s = (K8Signal)e.sig;
    const K8ColourEntry* entry = k8EntryForSignal(s);
    if (entry && entry->pattern != K8_PATTERN_ACTION) {
        inSignal   = s;
        prevSignal = s;
        if (entry->pattern == K8_PATTERN_SOLID) {
            solidSignal = s;
            solidColour = entry->colour1;
        }
    }
    flashy        = (e.flash != 0);
    flashThreeWay = false;
}

static void playbackStep() {
    if (!playing) return;
    uint32_t now = millis() - playStart;
    while (playIndex < recCount && recEvents[playIndex].t <= now) {
        applyRecorded(recEvents[playIndex]);
        playIndex++;
    }
    if (playIndex >= recCount) {
        playing = false;
        DBG_PRINTLN(F("[PLAY] done"));
    }
}
#else
#define eepromSaveRecording() do {} while (0)
#define eepromLoadRecording() do {} while (0)
static void recordEvent(K8Signal) {}
static void startRecording() {}
static void startPlayback() {}
static void playbackStep() {}
#endif // ENABLE_RECORDING

// ----------------------------------------------------------------------------
// Strobe helpers (replicating the Attiny behaviour)
// ----------------------------------------------------------------------------

// strobeplus: pick the next colour pair and start the three-way strobe.
static void strobePlus() {
    switch (strobePlusOptions) {
        case 0: oneSignal = SIG_RED;     twoSignal = SIG_BLUE;    break;
        case 1: oneSignal = SIG_BLUE;    twoSignal = SIG_GREEN;   break;
        case 2: oneSignal = SIG_GREEN;   twoSignal = SIG_RED;     break;
        case 3: oneSignal = SIG_CYAN;    twoSignal = SIG_MAGENTA; break;
        case 4: oneSignal = SIG_MAGENTA; twoSignal = SIG_YELLOW;  break;
        case 5: oneSignal = SIG_YELLOW;  twoSignal = SIG_CYAN;    break;
        default: break;
    }
    strobePlusOptions++;
    if (strobePlusOptions > strobePlusOptionsMax) strobePlusOptions = 0;

    flashy        = false;
    flashThreeWay = true;
    plusWay       = 0;
    previousMillis = millis();
    DBG_PRINTLN(F("[STROBE+] pair selected"));
}

// Three-way strobe: colour A - off - colour B - off.
static void flashThreeWayStep() {
    unsigned long now = millis();
    if (now - previousMillis < interval) return;
    previousMillis = now;

    CRGB c = CRGB::Black;
    if (plusWay == 0 || plusWay == 2) {
        const K8ColourEntry* e = k8EntryForSignal(plusWay == 0 ? oneSignal : twoSignal);
        if (e) c = e->colour1;
    }
    k8ShowColour(c);
    plusWay = (plusWay + 1) & 3;
}

// flashy: alternate the current solid colour with off.
static void flashStep() {
    unsigned long now = millis();
    if (now - previousMillis < interval) return;
    previousMillis = now;

    if (!ledState) {
        k8Clear();
    } else {
        k8ShowColour(solidColour);
    }
    ledState = !ledState;
}

// Render the currently selected signal's pattern.
static void renderCurrent() {
    const K8ColourEntry* entry = k8EntryForSignal(inSignal);
    if (!entry) {
        k8Clear();
        return;
    }
    k8RenderEntry(entry, interval);
}

// ----------------------------------------------------------------------------
// Signal handling
// ----------------------------------------------------------------------------
static void applySignal(K8Signal s) {
    recordEvent(s);            // no-op unless recording
    if (playing) playing = false; // any new command stops playback

    switch (s) {
        // Display patterns - select and (re)start.
        case SIG_RED: case SIG_GREEN: case SIG_BLUE: case SIG_YELLOW:
        case SIG_MAGENTA: case SIG_CYAN: case SIG_WHITE:
        case SIG_FADE: case SIG_RGBSTROBE: case SIG_RAINBOW:
        case SIG_HALFSTROBE: case SIG_BGSTROBE: case SIG_GRSTROBE:
        case SIG_DEMO:
        case SIG_EXTRA2: case SIG_EXTRA3: case SIG_EXTRA4:
        case SIG_EXTRA5: {
            inSignal      = s;
            prevSignal    = s;
            flashy        = false;
            flashThreeWay = false;
            const K8ColourEntry* e = k8EntryForSignal(s);
            if (e && e->pattern == K8_PATTERN_SOLID) {
                solidSignal = s;
                solidColour = e->colour1;
            }
            break;
        }

        case SIG_STROBEPLUS:
            strobePlus();
            break;

        case SIG_EXTRA1: // toggle strobing of the current solid colour
            if (flashThreeWay) flashThreeWay = false;
            flashy   = !flashy;
            inSignal = solidSignal;
            ledState = false;
            previousMillis = millis();
            break;

        case SIG_NEXT: // BRT+ / speed +
            if (isAnimating()) {
                if (interval > 5 + 20) interval -= 20; else interval = 5;
                DBG_PRINT(F("[SPEED] interval="));
                DBG_PRINTLN(interval);
            } else {
                brightnessStep(+1);
            }
            break;

        case SIG_PREVIOUS: // BRT- / speed -
            if (isAnimating()) {
                if (interval < 500 - 20) interval += 20; else interval = 500;
                DBG_PRINT(F("[SPEED] interval="));
                DBG_PRINTLN(interval);
            } else {
                brightnessStep(-1);
            }
            break;

        case SIG_ON: // start recording
            startRecording();
            break;

        case SIG_OFF: // stop recording / start playback
            startPlayback();
            // If playback started, the t=0 seed event is applied by
            // playbackStep() in this same loop.  Do not blank the strip first.
            if (!playing) {
                inSignal      = SIG_EXTRA5;
                flashy        = false;
                flashThreeWay = false;
                k8Clear();
            }
            break;

        case SIG_NONE:
        default:
            break;
    }
}

// ----------------------------------------------------------------------------
// Arduino entry points
// ----------------------------------------------------------------------------
void setup() {
    DBG_BEGIN();
    delay(50);
    DBG_PRINTLN(F(""));
    DBG_PRINTLN(F("StickMan K8 Compatible - starting"));
    DBG_PRINT(F("[BOOT] reset reason="));
    DBG_PRINTLN((int)esp_reset_reason());

    // WiFi/Bluetooth are never initialised, so the radio stays off and no
    // WiFi stack code is linked in.

    // LED strip
    FastLED.addLeds<LED_TYPE, LED_DATA_PIN, LED_COLOR_ORDER>(leds, NUM_LEDS);
    FastLED.setBrightness(brightness);
    k8Clear();

    // IR receiver
    k8RemoteBegin();

#if ENABLE_RECORDING
    EEPROM.begin(EEPROM_SIZE);
    eepromLoadRecording();
#endif

    // Start on blue, exactly like the Attiny firmware.
    inSignal    = SIG_BLUE;
    prevSignal  = SIG_BLUE;
    solidSignal = SIG_BLUE;
    solidColour = CRGB::Blue;
    k8ShowColour(solidColour);

    DBG_PRINTLN(F("Ready"));
}

void loop() {
    // New IR command?
    K8Signal s = k8RemotePoll();
    if (s != SIG_NONE) {
        applySignal(s);
    }

    // Replay a recorded sequence (may update inSignal / flashy).
    playbackStep();

    // Render the active mode.
    if (flashThreeWay) {
        flashThreeWayStep();
    } else if (flashy) {
        flashStep();
    } else {
        renderCurrent();
    }

    // Heartbeat: proves whether the loop is still alive when IR goes quiet.
    static uint32_t lastHeartbeatMs = 0;
    if (millis() - lastHeartbeatMs >= 2000) {
        lastHeartbeatMs = millis();
        DBG_PRINT(F("[HB] up="));
        DBG_PRINT(millis() / 1000);
        DBG_PRINT(F("s ir="));
        DBG_PRINT(k8RemoteFrameCount());
        DBG_PRINT(F(" heap="));
        DBG_PRINT(ESP.getFreeHeap());
        DBG_PRINT(F(" sig="));
        DBG_PRINTLN(k8SignalName(inSignal));
    }
    yield();
}