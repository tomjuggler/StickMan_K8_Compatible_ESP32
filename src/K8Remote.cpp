#include "K8Remote.h"

/*
 * IRremote 4.4.3 configuration - these defines MUST appear before the
 * <IRremote.hpp> include.
 *
 *   DECODE_NEC            only decode the NEC protocol used by the K8 remote
 *   NO_LED_FEEDBACK_CODE  no feedback-LED code (we drive a WS2812 strip,
 *                         and the onboard LED must not be toggled)
 */
#define DECODE_NEC
#define NO_LED_FEEDBACK_CODE
#include <IRremote.hpp>

/*
 * Chinese 24-key remote (extended NEC address 0xEF00).
 *
 * The cheap LED-controller remote sends 24 codes.  Its command bytes overlap
 * the K8 command values, so dispatch on (address, command) and not on the
 * command byte alone.  Every entry maps onto an existing K8Signal so the
 * renderer and the EEPROM record/playback format stay unchanged.
 */
struct ChineseKey {
    uint8_t  cmd;
    K8Signal sig;
};

static const ChineseKey cnMap[] = {
    // Control block
    {0x00, SIG_NEXT},       // BRT+  (speed when animating, else brightness)
    {0x01, SIG_PREVIOUS},   // BRT-  (speed when animating, else brightness)
    {0x02, SIG_OFF},        // OFF
    {0x03, SIG_ON},         // ON
    {0x04, SIG_RED},        // R
    {0x05, SIG_GREEN},      // G
    {0x06, SIG_BLUE},       // B
    {0x07, SIG_WHITE},      // W
    {0x0B, SIG_EXTRA1},     // FLASH (toggle flashing)
    {0x0F, SIG_STROBEPLUS},  // STROBE - parity with K8 Strobe+
    {0x13, SIG_FADE},       // FADE
    {0x17, SIG_EXTRA5},     // SMOOTH = LEDs off

    // Captured colour swatches
    {0x08, SIG_RGBSTROBE},  // 1  rgbstrobe
    {0x09, SIG_RAINBOW},    // 2  rainbow
    {0x0A, SIG_HALFSTROBE}, // 3  halfstrobe
    {0x0C, SIG_BGSTROBE},   // 4  bgstrobe
    {0x0D, SIG_GRSTROBE},   // 5  grstrobe
    {0x0E, SIG_DEMO},       // 6  demo
    {0x10, SIG_EXTRA2},     // 7  cyan - magenta strobe
    {0x11, SIG_EXTRA3},     // 8  magenta - yellow strobe
    {0x12, SIG_EXTRA4},     // 9  yellow - cyan strobe
    {0x14, SIG_YELLOW},     // 10 yellow
    {0x15, SIG_CYAN},       // 11 cyan
    {0x16, SIG_MAGENTA},    // 12 magenta
};

void k8RemoteBegin() {
    // IRremote 4.4.3 disables LED feedback by default, so begin(pin) is enough.
    // On ESP32 the receiver is sampled from a 50 us hardware-timer interrupt;
    // FastLED uses RMT, so IR decoding continues during FastLED.show().
    IrReceiver.begin(IR_RECEIVE_PIN);
    DBG_PRINT(F("[IR] receiver started on pin "));
    DBG_PRINTLN(IR_RECEIVE_PIN);
}

/*
 * Receiver watchdog.
 *
 * IRremote 4.4.3 samples the receiver from a 50 us hardware-timer interrupt on
 * ESP32.  On the ESP32-C3 that receive path can wedge: the sampling timer
 * stops firing, or the state machine is left in MARK/SPACE after an electrical
 * glitch (the WS2812 strip switching is a good source of those).  Once that
 * happens decode() never returns a frame again and only a board reset helps.
 *
 * Detect both conditions and re-arm the receiver instead:
 *   - the sampling timer is dead when TickCounterForISR stops advancing
 *     (it increments every 50 us and is clipped at UINT16_MAX while idle),
 *     or when the input is held LOW with the state machine still IDLE
 *     (a real mark would have moved it to MARK within 50 us);
 *   - the state machine is wedged when it sits in MARK/SPACE far longer than
 *     any NEC frame (a complete frame including the trailing gap is ~110 ms).
 */
static void k8ReceiverWatchdog() {
    static uint32_t lastCheckMs = 0;
    static uint32_t lastTick    = 0;
    static bool     haveTick    = false;
    static uint8_t  lastState   = IR_REC_STATE_IDLE;
    static uint32_t changedMs   = 0;
    static uint32_t lowSinceMs  = 0;
    static uint32_t lastRearmMs = 0;

    uint32_t now = millis();
    if (now - lastCheckMs < 50) return;
    lastCheckMs = now;

    uint32_t tick  = irparams.TickCounterForISR;
    uint8_t  state = irparams.StateForISR;

    // 1) Sampling timer no longer ticking (skip the clipped idle value).
    bool tickStalled = haveTick && (tick == lastTick) && (tick < UINT16_MAX);

    // 2) Input held LOW while still IDLE - the timer is not sampling at all.
    if (digitalRead(IR_RECEIVE_PIN) == LOW) {
        if (lowSinceMs == 0) lowSinceMs = now;
    } else {
        lowSinceMs = 0;
    }
    bool inputIgnored = (lowSinceMs != 0) && (state == IR_REC_STATE_IDLE) &&
                        (now - lowSinceMs > 5);

    // 3) State machine stuck mid-frame for far longer than any NEC frame.
    if (state != lastState) {
        lastState = state;
        changedMs = now;
    }
    bool stateWedged = (state == IR_REC_STATE_MARK || state == IR_REC_STATE_SPACE) &&
                       (now - changedMs > 250);

    if ((tickStalled || inputIgnored || stateWedged) &&
        (now - lastRearmMs >= 500)) {
        lastRearmMs = now;
#if SERIAL_DEBUG
        if (tickStalled || inputIgnored) {
            DBG_PRINTLN(F("[IR] watchdog: timer stalled - re-arming receiver"));
        } else {
            DBG_PRINTLN(F("[IR] watchdog: receiver wedged - re-arming receiver"));
        }
#endif
        noInterrupts();
        irparams.StateForISR      = IR_REC_STATE_IDLE;
        irparams.TickCounterForISR = 0;
        interrupts();
        IrReceiver.start(); // make sure the sampling timer is running again
        lastState   = IR_REC_STATE_IDLE;
        changedMs   = now;
        lowSinceMs  = 0;
        tick        = 0;
    }

    lastTick = tick;
    haveTick = true;
}

K8Signal k8RemotePoll() {
    k8ReceiverWatchdog();
    if (!IrReceiver.decode()) {
        return SIG_NONE; // no new frame yet
    }

    const IRData& d = IrReceiver.decodedIRData;

    // Only accept complete (non-repeat) 32-bit NEC-family frames.
    if ((d.flags & IRDATA_FLAGS_IS_REPEAT) || d.numberOfBits != 32) {
        IrReceiver.resume();
        return SIG_NONE;
    }

    // K8 uses standard NEC address 0x00; the Chinese remote uses the extended
    // address 0xEF00.  Some Chinese frames are reported as ONKYO because a
    // received ~command bit is occasionally corrupted, so do not filter on
    // protocol - the address is the reliable discriminator.
    const bool chinese = (d.address == 0xEF00);
    const uint8_t command = (uint8_t)(d.command & 0xFF);
    IrReceiver.resume(); // ready for the next frame before doing any work

    if (chinese) {
        for (size_t i = 0; i < sizeof(cnMap) / sizeof(cnMap[0]); i++) {
            if (cnMap[i].cmd == command) {
#if SERIAL_DEBUG
                DBG_PRINT(F("[IR] CN cmd=0x"));
                DBG_PRINT(command, HEX);
                DBG_PRINT(F(" -> "));
                DBG_PRINTLN(k8SignalName(cnMap[i].sig));
#endif
                return cnMap[i].sig;
            }
        }
#if SERIAL_DEBUG
        DBG_PRINT(F("[IR] CN cmd=0x"));
        DBG_PRINT(command, HEX);
        DBG_PRINTLN(F(" (unmapped)"));
#endif
        return SIG_NONE;
    }

    // K8 remote: match on the NEC command byte only, exactly as before.
    if (command == SIG_NONE) {
        return SIG_NONE;
    }

#if SERIAL_DEBUG
    DBG_PRINT(F("[IR] NEC addr=0x"));
    DBG_PRINT(d.address, HEX);
    DBG_PRINT(F(" cmd=0x"));
    DBG_PRINT(command, HEX);
    DBG_PRINT(F(" ("));
    DBG_PRINT(k8SignalName((K8Signal)command));
    DBG_PRINTLN(F(")"));
#endif

    return (K8Signal)command;
}

const char* k8SignalName(K8Signal signal) {
    switch (signal) {
        case SIG_RED:        return "red";
        case SIG_GREEN:      return "green";
        case SIG_BLUE:       return "blue";
        case SIG_YELLOW:     return "yellow";
        case SIG_MAGENTA:    return "magenta";
        case SIG_CYAN:       return "cyan";
        case SIG_WHITE:      return "white";
        case SIG_FADE:       return "fade";
        case SIG_RGBSTROBE:  return "rgbstrobe";
        case SIG_STROBEPLUS: return "strobeplus";
        case SIG_RAINBOW:    return "rainbow";
        case SIG_HALFSTROBE: return "halfstrobe";
        case SIG_GRSTROBE:   return "grstrobe";
        case SIG_BGSTROBE:   return "bgstrobe";
        case SIG_DEMO:       return "demo";
        case SIG_NEXT:       return "next";
        case SIG_PREVIOUS:   return "previous";
        case SIG_ON:         return "on";
        case SIG_OFF:        return "off";
        case SIG_EXTRA1:     return "extra1";
        case SIG_EXTRA2:     return "extra2";
        case SIG_EXTRA3:     return "extra3";
        case SIG_EXTRA4:     return "extra4";
        case SIG_EXTRA5:     return "extra5";
        case SIG_NONE:
        default:             return "unknown";
    }
}