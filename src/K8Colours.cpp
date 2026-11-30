#include "K8Colours.h"

// ============================================================================
// K8 signal table
//
// Signal codes are the NEC command bytes received from the K8 remote (see
// K8Remote.h).  Colours and pattern behaviours are taken from the Attiny K8
// firmware (ReceiveIRLRemoteForAttiny, branch master):
//
//   Red / Green / Blue / Yellow / Cyan / Magenta / White  -> solid colour
//   Fade        -> colour fade
//   Strobeplus  -> red-blue / blue-green / green-red / cyan-magenta /
//                  magenta-yellow / yellow-cyan (pair cycles on each press)
//   RGBStrobe   -> red-green-blue strobe
//   Rainbow     -> red-green-blue-cyan-yellow-magenta cycle
//   Halfstrobe  -> blue-red strobe
//   BGStrobe    -> blue-green strobe
//   GRStrobe    -> green-red strobe
//   Demo        -> slow colour cycle
//   Extra2/3/4  -> cyan-magenta / magenta-yellow / yellow-cyan strobes
//   Extra5      -> off
// ============================================================================
static const K8ColourEntry k8Table[] = {
    // --- Solid colours ---
    {SIG_RED,     "red",     K8_PATTERN_SOLID,      CRGB::Red,     CRGB::Black},
    {SIG_GREEN,   "green",   K8_PATTERN_SOLID,      CRGB::Green,   CRGB::Black},
    {SIG_BLUE,    "blue",    K8_PATTERN_SOLID,      CRGB::Blue,    CRGB::Black},
    {SIG_YELLOW,  "yellow",  K8_PATTERN_SOLID,      CRGB::Yellow,  CRGB::Black},
    {SIG_MAGENTA, "magenta", K8_PATTERN_SOLID,      CRGB::Magenta, CRGB::Black},
    {SIG_CYAN,    "cyan",    K8_PATTERN_SOLID,      CRGB::Cyan,    CRGB::Black},
    {SIG_WHITE,   "white",   K8_PATTERN_SOLID,      CRGB::White,   CRGB::Black},

    // --- Effects ---
    {SIG_FADE,       "fade",       K8_PATTERN_FADE,       CRGB::Black, CRGB::Black},
    {SIG_RGBSTROBE,  "rgbstrobe",  K8_PATTERN_RGBSTROBE,  CRGB::Black, CRGB::Black},
    {SIG_STROBEPLUS, "strobeplus", K8_PATTERN_PAIR,       CRGB::Red,   CRGB::Blue},
    {SIG_RAINBOW,    "rainbow",    K8_PATTERN_RAINBOW,    CRGB::Black, CRGB::Black},
    {SIG_HALFSTROBE, "halfstrobe", K8_PATTERN_PAIR,       CRGB::Blue,  CRGB::Red},
    {SIG_GRSTROBE,   "grstrobe",   K8_PATTERN_PAIR,       CRGB::Green, CRGB::Red},
    {SIG_BGSTROBE,   "bgstrobe",   K8_PATTERN_PAIR,       CRGB::Blue,  CRGB::Green},
    {SIG_DEMO,       "demo",       K8_PATTERN_DEMO,       CRGB::Black, CRGB::Black},

    // --- Actions (no direct display change) ---
    {SIG_NEXT,     "next",     K8_PATTERN_ACTION, CRGB::Black, CRGB::Black},
    {SIG_PREVIOUS, "previous", K8_PATTERN_ACTION, CRGB::Black, CRGB::Black},
    {SIG_ON,       "on",       K8_PATTERN_ACTION, CRGB::Black, CRGB::Black},
    {SIG_OFF,      "off",      K8_PATTERN_ACTION, CRGB::Black, CRGB::Black},

    // --- Extra buttons ---
    {SIG_EXTRA1, "extra1", K8_PATTERN_ACTION, CRGB::Black,   CRGB::Black},
    {SIG_EXTRA2, "extra2", K8_PATTERN_PAIR,   CRGB::Cyan,    CRGB::Magenta},
    {SIG_EXTRA3, "extra3", K8_PATTERN_PAIR,   CRGB::Magenta, CRGB::Yellow},
    {SIG_EXTRA4, "extra4", K8_PATTERN_PAIR,   CRGB::Yellow,  CRGB::Cyan},
    {SIG_EXTRA5, "extra5", K8_PATTERN_OFF,    CRGB::Black,   CRGB::Black},
};

int k8TableSize() {
    return sizeof(k8Table) / sizeof(k8Table[0]);
}

const K8ColourEntry* k8EntryAt(int index) {
    if (index < 0 || index >= k8TableSize()) return NULL;
    return &k8Table[index];
}

const K8ColourEntry* k8EntryForSignal(K8Signal signal) {
    for (int i = 0; i < k8TableSize(); i++) {
        if (k8Table[i].signal == signal) return &k8Table[i];
    }
    return NULL;
}

const char* k8PatternName(K8PatternType type) {
    switch (type) {
        case K8_PATTERN_SOLID:     return "solid";
        case K8_PATTERN_PAIR:      return "pair";
        case K8_PATTERN_FADE:      return "fade";
        case K8_PATTERN_RGBSTROBE: return "rgbstrobe";
        case K8_PATTERN_RAINBOW:   return "rainbow";
        case K8_PATTERN_DEMO:      return "demo";
        case K8_PATTERN_OFF:       return "off";
        case K8_PATTERN_ACTION:
        default:                   return "action";
    }
}

// ============================================================================
// Output
// ============================================================================

// Set every LED to `colour`.  FastLED.show() is only called when the colour
// actually changes, which keeps the strip from being re-latched every loop
// (and keeps IR reception undisturbed as much as possible).
void k8ShowColour(CRGB colour) {
    static CRGB current = CRGB::Black;
    static bool  valid   = false;

    if (valid && current.r == colour.r && current.g == colour.g &&
        current.b == colour.b) {
        return; // nothing to do
    }
    current = colour;
    valid   = true;

    for (int i = 0; i < NUM_LEDS; i++) {
        leds[i] = colour;
    }
    FastLED.show();
}

void k8Clear() {
    k8ShowColour(CRGB::Black);
}

// ============================================================================
// Pattern renderer
// ============================================================================
void k8RenderPattern(K8PatternType type, CRGB colour1, CRGB colour2,
                     unsigned long intervalMs) {
    // Animation state, reset whenever the requested pattern changes.
    static K8PatternType lastType = K8_PATTERN_OFF;
    static CRGB lastC1 = CRGB::Black;
    static CRGB lastC2 = CRGB::Black;
    static uint8_t step = 0;
    static unsigned long lastAnim = 0;

    const bool changed = (type != lastType) ||
                         (colour1.r != lastC1.r || colour1.g != lastC1.g || colour1.b != lastC1.b) ||
                         (colour2.r != lastC2.r || colour2.g != lastC2.g || colour2.b != lastC2.b);
    if (changed) {
        lastType = type;
        lastC1 = colour1;
        lastC2 = colour2;
        step = 0;
        lastAnim = millis();
    }

    unsigned long now = millis();

    switch (type) {
        case K8_PATTERN_SOLID:
            k8ShowColour(colour1);
            break;

        case K8_PATTERN_OFF:
            k8Clear();
            break;

        case K8_PATTERN_PAIR:
            if (now - lastAnim >= intervalMs) {
                lastAnim = now;
                step ^= 1;
            }
            k8ShowColour(step ? colour2 : colour1);
            break;

        case K8_PATTERN_RGBSTROBE: {
            static const CRGB rgb[3] = {CRGB::Red, CRGB::Green, CRGB::Blue};
            if (now - lastAnim >= intervalMs) {
                lastAnim = now;
                step = (step + 1) % 3;
            }
            k8ShowColour(rgb[step]);
            break;
        }

        case K8_PATTERN_RAINBOW: {
            // RGBCYM, matching the Attiny 'Rainbow' pattern.
            static const CRGB rainbow[6] = {CRGB::Red,   CRGB::Green, CRGB::Blue,
                                            CRGB::Cyan,  CRGB::Yellow, CRGB::Magenta};
            if (now - lastAnim >= intervalMs) {
                lastAnim = now;
                step = (step + 1) % 6;
            }
            k8ShowColour(rainbow[step]);
            break;
        }

        case K8_PATTERN_DEMO: {
            // Slow colour cycle.  The Attiny used a fixed 10 s step; we use a
            // faster, user-friendly step of 8 x interval (~1 s at 125 ms).
            static const CRGB demo[6] = {CRGB::Red,   CRGB::Green, CRGB::Blue,
                                         CRGB::Cyan,  CRGB::Yellow, CRGB::Magenta};
            unsigned long demoStep = intervalMs * 8;
            if (demoStep < 250) demoStep = 250;
            if (now - lastAnim >= demoStep) {
                lastAnim = now;
                step = (step + 1) % 6;
            }
            k8ShowColour(demo[step]);
            break;
        }

        case K8_PATTERN_FADE: {
            // Hue fade through the spectrum.  Step size is scaled so that a
            // shorter interval (Next) fades faster.
            static uint8_t hue = 0;
            if (now - lastAnim >= intervalMs) {
                lastAnim = now;
                hue += 4;
            }
            CRGB c;
            c.setHue(hue);
            k8ShowColour(c);
            break;
        }

        case K8_PATTERN_ACTION:
        default:
            // No display change - handled by the controller.
            break;
    }
}

void k8RenderEntry(const K8ColourEntry* entry, unsigned long intervalMs) {
    if (!entry) return;
    k8RenderPattern(entry->pattern, entry->colour1, entry->colour2, intervalMs);
}