#ifndef K8_REMOTE_H
#define K8_REMOTE_H

/*
 * K8Remote.h - K8 remote signal definitions and IR receiver wrapper.
 *
 * The K8 handheld remote speaks NEC.  The original Attiny firmware
 * (ReceiveIRLRemoteForAttiny, branch master) only ever looks at the NEC
 * command byte, so each K8Signal below is exactly that command byte.
 * This keeps the mapping byte-for-byte compatible with the equipment code.
 */

#include <stdint.h>
#include "Globals.h"

// K8 remote signals (NEC command bytes).
enum K8Signal : uint8_t {
    SIG_NONE = 0x00,

    // --- Solid colours ---
    SIG_RED      = 0x08,
    SIG_GREEN    = 0x09,
    SIG_BLUE     = 0x0A,
    SIG_YELLOW   = 0x0B,
    SIG_MAGENTA  = 0x0C,
    SIG_CYAN     = 0x0D,
    SIG_WHITE    = 0x0E,

    // --- Effects ---
    SIG_FADE       = 0x0F,
    SIG_RGBSTROBE  = 0x14,
    SIG_STROBEPLUS = 0x15,
    SIG_RAINBOW    = 0x16,
    SIG_HALFSTROBE = 0x17,
    SIG_GRSTROBE   = 0x18,
    SIG_BGSTROBE   = 0x19,
    SIG_DEMO       = 0x1A,

    // --- Actions ---
    SIG_NEXT     = 0x04,
    SIG_PREVIOUS = 0x05,
    SIG_ON       = 0x06,
    SIG_OFF      = 0x07,

    // --- Extra buttons ---
    SIG_EXTRA1 = 0x1B, // strobing on/off (flashy toggle)
    SIG_EXTRA2 = 0x11, // cyan - magenta strobe
    SIG_EXTRA3 = 0x10, // magenta - yellow strobe
    SIG_EXTRA4 = 0x12, // yellow - cyan strobe
    SIG_EXTRA5 = 0x13  // off
};

// Initialise the IR receiver.  Call once from setup().
void k8RemoteBegin();

// Poll the receiver and return the newest K8 signal.
// Returns SIG_NONE when no complete, non-repeat NEC frame was received.
K8Signal k8RemotePoll();

// Number of IR frames received (including repeats) since boot - diagnostics.
uint32_t k8RemoteFrameCount();

// Human readable name for a signal (Serial diagnostics only).
const char* k8SignalName(K8Signal signal);

#endif // K8_REMOTE_H