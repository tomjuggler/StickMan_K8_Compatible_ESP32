#ifndef GLOBALS_H
#define GLOBALS_H

/*
 * Globals.h - shared configuration and declarations for the StickMan K8 firmware.
 *
 * Platform: ESP32-C3 (single-core RISC-V).
 * Provided "as is" - IR in, LED out, nothing else.
 */

#if !defined(ESP32)
#error "Unsupported platform - this project requires an ESP32 (ESP32-C3) board."
#endif

#include <Arduino.h>
#include <FastLED.h>

// ----------------------------------------------------------------------------
// Compile-time configuration (override with -D flags in platformio.ini)
// ----------------------------------------------------------------------------

// IR receiver data pin (GPIO3 by default).
// The ESP32-C3 exposes GPIO0..GPIO10 and GPIO20/21.  Avoid GPIO11..17 (SPI
// flash), GPIO18/19 (native USB) and the strapping pins GPIO2/8/9.  Any
// remaining GPIO can be used as an interrupt source for the receiver.
#ifndef IR_RECEIVE_PIN
#define IR_RECEIVE_PIN 3
#endif

// WS2812 strip data pin (GPIO4 by default).
#ifndef LED_DATA_PIN
#define LED_DATA_PIN 4
#endif

// Number of addressable LEDs on the strip.
#ifndef NUM_LEDS
#define NUM_LEDS 20
#endif

// Master brightness 0..255.  Kept below full to limit current draw
// (20 x WS2812 at full white can exceed what a USB port can supply).
#ifndef LED_BRIGHTNESS
#define LED_BRIGHTNESS 128
#endif

// Enable NVS-backed record/playback for the On/Off remote buttons.
// (The Arduino EEPROM API on ESP32 emulates EEPROM in NVS.)
#ifndef ENABLE_RECORDING
#define ENABLE_RECORDING 1
#endif

// Serial diagnostics (0 disables, 1 enables at 115200).
#ifndef SERIAL_DEBUG
#define SERIAL_DEBUG 1
#endif

// LED strip type and colour order.
#define LED_TYPE WS2812B
#define LED_COLOR_ORDER GRB

#if SERIAL_DEBUG
#define DBG_BEGIN() Serial.begin(115200)
#define DBG_PRINT(...) Serial.print(__VA_ARGS__)
#define DBG_PRINTLN(...) Serial.println(__VA_ARGS__)
#else
#define DBG_BEGIN()
#define DBG_PRINT(...)
#define DBG_PRINTLN(...)
#endif

// ----------------------------------------------------------------------------
// Shared globals (defined in src/main.cpp)
// ----------------------------------------------------------------------------
extern CRGB leds[NUM_LEDS];

static_assert(NUM_LEDS > 0, "NUM_LEDS must be greater than zero");

#endif // GLOBALS_H