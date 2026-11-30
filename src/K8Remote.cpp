#include "K8Remote.h"

/*
 * TinyIRReceiver configuration - these defines MUST appear before the
 * <TinyIRReceiver.hpp> include.
 *
 *   USE_EXTENDED_NEC_PROTOCOL      read the 16 bit address as one value
 *                                  (no address parity check).  The Chinese
 *                                  remote uses the extended address 0xEF00.
 *   NO_LED_RECEIVE_FEEDBACK_CODE   no feedback-LED code: we drive a WS2812
 *                                  strip and must not touch LED_BUILTIN.
 *
 * Unlike the IrReceiver timer capture used before, TinyIRReceiver decodes from
 * a pin-change (GPIO edge) interrupt using micros().  There is no 50 us
 * sampling timer that FastLED.show()/RMT activity can starve, and its state
 * machine resets itself on any invalid timing, so it cannot stay wedged.
 */
#define USE_EXTENDED_NEC_PROTOCOL
#define NO_LED_RECEIVE_FEEDBACK_CODE
#include <TinyIRReceiver.hpp>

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
    // TinyIRReceiver attaches a pin-change (GPIO edge) interrupt and decodes
    // NEC from micros() timings.  There is no periodic sampling timer, so
    // FastLED.show()/RMT cannot starve the receiver.
    bool ok = initPCIInterruptForTinyReceiver();
    DBG_PRINT(F("[IR] TinyIR receiver on pin "));
    DBG_PRINT(IR_RECEIVE_PIN);
    if (ok) {
        DBG_PRINTLN(F(""));
    } else {
        DBG_PRINTLN(F(" - interrupt attach FAILED"));
    }
}

static uint32_t sIrFrameCount = 0;

uint32_t k8RemoteFrameCount() {
    return sIrFrameCount;
}

K8Signal k8RemotePoll() {
    if (!TinyReceiverDecode()) {
        return SIG_NONE; // no new frame yet
    }

    sIrFrameCount++;

    const uint16_t address = TinyIRReceiverData.Address;
    const uint8_t  command = (uint8_t)(TinyIRReceiverData.Command & 0xFF);
    const uint8_t  flags   = TinyIRReceiverData.Flags;

    // NEC repeat frames carry no new address/command - ignore them.  The
    // decoder has already cleared its "new data" flag, so no resume is needed.
    if (flags & IRDATA_FLAGS_IS_REPEAT) {
        return SIG_NONE;
    }

    // K8 uses the standard NEC address 0x00 (extended-NEC view: 0xFF00); the
    // Chinese remote uses the extended address 0xEF00.  Dispatch on the
    // address, not the command byte, because the command values overlap.
    const bool chinese = (address == 0xEF00);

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
    DBG_PRINT(address, HEX);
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