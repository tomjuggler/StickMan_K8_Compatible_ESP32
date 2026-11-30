#ifndef K8_COLOURS_H
#define K8_COLOURS_H

/*
 * K8Colours.h - K8 colour/pattern table and FastLED renderer.
 *
 * The table maps each K8 remote signal to a display pattern and colours,
 * adapted from the original Attiny K8 firmware (branch master) and the
 * ESP32 SmartPoi 'K8Colours' reference.
 */

#include "Globals.h"
#include "K8Remote.h"

// Display patterns (from the Attiny K8 signal list).
enum K8PatternType {
    K8_PATTERN_SOLID,     // static single colour
    K8_PATTERN_PAIR,      // two-colour alternation (colour1 / colour2)
    K8_PATTERN_FADE,      // hue fade through the spectrum
    K8_PATTERN_RGBSTROBE, // red -> green -> blue strobe
    K8_PATTERN_RAINBOW,   // red, green, blue, cyan, yellow, magenta
    K8_PATTERN_DEMO,      // slow colour cycle (like the Attiny 'Demo')
    K8_PATTERN_OFF,       // all LEDs off
    K8_PATTERN_ACTION     // changes controller state only (speed / strobe / record)
};

// One row of the K8 signal table.
struct K8ColourEntry {
    K8Signal      signal;   // received K8 signal
    const char*   name;     // lowercase name (diagnostics)
    K8PatternType pattern;  // default display pattern
    CRGB          colour1;  // primary colour
    CRGB          colour2;  // secondary colour (pair strobes)
};

// Table access.
int k8TableSize();
const K8ColourEntry* k8EntryAt(int index);
const K8ColourEntry* k8EntryForSignal(K8Signal signal);
const char* k8PatternName(K8PatternType type);

// Output helpers - drive the whole strip at once.
void k8ShowColour(CRGB colour);
void k8Clear();

// Render one frame of a pattern.
//   intervalMs - animation step time in milliseconds
void k8RenderPattern(K8PatternType type, CRGB colour1, CRGB colour2,
                     unsigned long intervalMs);

// Render the default pattern of a table entry.
void k8RenderEntry(const K8ColourEntry* entry, unsigned long intervalMs);

#endif // K8_COLOURS_H