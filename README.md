# StickMan K8 Compatible - ESP32-C3

A PlatformIO firmware for the **ESP32-C3** (Super Mini / DevKitM-1) that
receives IR commands from the **K8 juggling-equipment remote** and renders the
corresponding colour / pattern on a **WS2812 LED strip** via FastLED.

**IR in, LED out - nothing else.** No WiFi, no OTA, no web server.

> **Fork note** - this is the ESP32-C3 fork of
> `StickMan_K8_Compatible` (branch `chinese_remote`, commit `70b0fe3`).
> The application logic, K8 colour table and remote mapping are unchanged;
> only the platform, pins, IR library version and EEPROM semantics differ.

The colour mapping and pattern behaviour are adapted from the original
Attiny85 K8 firmware (`ReceiveIRLRemoteForAttiny`, branch `master`) so the
ESP32-C3 behaves as closely as possible to the equipment that is already in use.

---

## Hardware / wiring

| Signal | ESP32-C3 pin | Notes |
|--------|--------------|-------|
| IR receiver `OUT`  | `GPIO3` | 38 kHz demodulator (VS1838B / TSOP4838). `VCC` -> 3V3, `GND` -> GND |
| WS2812 strip `DIN` | `GPIO4` | Data in. `5V` -> 5V, `GND` -> GND (common ground with the C3) |

Both pins are configurable - see `build_flags` in `platformio.ini`:

```ini
-D IR_RECEIVE_PIN=3    ; GPIO3
-D LED_DATA_PIN=4      ; GPIO4
-D NUM_LEDS=20
-D LED_BRIGHTNESS=128
```

GPIO3 and GPIO4 are safe on the ESP32-C3: they are not strapping pins
(GPIO2/8/9), not SPI-flash pins (GPIO11-17) and not the native USB pins
(GPIO18/19). Any other free GPIO also works for either signal.

> Power: 20 x WS2812 at full white draws ~1.2 A. `LED_BRIGHTNESS` defaults to
> 128 (50%) to stay within what a USB supply can deliver. Raise it only with a
> suitable 5 V supply, and keep the strip's ground tied to the C3's ground.

---

## Build & upload

```bash
pio run -e esp32c3             # build
pio run -e esp32c3 -t upload   # flash
pio device monitor             # 115200 baud diagnostics
```

Serial goes over the ESP32-C3 native USB CDC (`ARDUINO_USB_CDC_ON_BOOT=1`), so
no external USB-UART adapter is needed on a Super Mini.

Serial diagnostics are enabled by default (`-D SERIAL_DEBUG=1`). Set it to `0`
for a quieter, slightly smaller build.

---

## Dependencies

| Library | Version | Why |
|---------|---------|-----|
| `fastled/FastLED` | 3.10.1 | WS2812 strip driver (RMT on ESP32) |
| `IRremote` (Git tag) | **v4.4.3** | NEC receive; the version proven on ESP32 in the SmartPoi reference project |

**Why IRremote 4.4.3 and not a newer 4.x?**
The ESP32-C3 reference project (`SmartPoi_ESP32_Single_Colour_Remote`) pins
`IRremote` **4.4.3**: newer 4.x releases regress on ESP32 (timer setup / Arduino
core 3.x interactions), so 4.4.3 is kept deliberately. Its bundled
`TinyIRReceiver` decodes NEC from a pin-change (GPIO edge) interrupt using
`micros()`, and exposes the K8 command byte as `TinyIRReceiverData.Command`.

> The PlatformIO registry only carries 4.4.0-4.4.2 and then 4.5.0+, so the
> exact 4.4.3 release is pulled from its GitHub tag
> (`https://github.com/Arduino-IRremote/Arduino-IRremote.git#v4.4.3`).

**Why `IRremote` and not `IRremoteESP8266`?**
Both reference projects already use `IRremote` 4.x. `IRremoteESP8266` is a
perfectly good alternative - only `K8Remote.cpp` would change - but it is not
the library validated with this remote.

**FastLED + IR coexistence.** FastLED transmits over the ESP32 RMT peripheral.
IR reception uses IRremote's `TinyIRReceiver`, which decodes from a pin-change
(GPIO edge) interrupt and `micros()` timings. There is no 50 us sampling timer
for the strip refresh to starve, so reception does not die during
`FastLED.show()`. (The timer-based `IrReceiver` was found to stop receiving on
the C3 after a while and was replaced by the edge-interrupt decoder.)

---

## K8 remote signal -> pattern map

The K8 remote uses **NEC** encoding. The firmware matches on the NEC **command
byte** only (the Attiny firmware ignores the address), so these are exactly the
values in `ReceiveIRLRemoteForAttiny.ino` (branch `master`).

| Button | Command | Pattern |
|--------|---------|---------|
| Red | `0x08` | solid red |
| Green | `0x09` | solid green |
| Blue | `0x0A` | solid blue |
| Yellow | `0x0B` | solid yellow |
| Magenta | `0x0C` | solid magenta |
| Cyan | `0x0D` | solid cyan |
| White | `0x0E` | solid white |
| Fade | `0x0F` | hue fade |
| RGBStrobe | `0x14` | red -> green -> blue strobe |
| Strobeplus | `0x15` | three-way strobe; pair cycles each press (R-B, B-G, G-R, C-M, M-Y, Y-C) |
| Rainbow | `0x16` | red, green, blue, cyan, yellow, magenta cycle |
| Halfstrobe | `0x17` | blue - red strobe |
| GRStrobe | `0x18` | green - red strobe |
| BGStrobe | `0x19` | blue - green strobe |
| Demo | `0x1A` | slow colour cycle |
| Next | `0x04` | speed ++ while animating, otherwise brightness ++ |
| Previous | `0x05` | speed -- while animating, otherwise brightness -- |
| On | `0x06` | start recording a sequence |
| Off | `0x07` | stop recording / start playback, then LEDs off |
| Extra1 | `0x1B` | toggle 'flashy' strobe of the current solid colour |
| Extra2 | `0x11` | cyan - magenta strobe |
| Extra3 | `0x10` | magenta - yellow strobe |
| Extra4 | `0x12` | yellow - cyan strobe |
| Extra5 | `0x13` | off |

Startup colour is **blue**, matching `Blue()` in the Attiny `setup()`.

---

## Chinese 24-key remote

Both remotes work at the same time. The K8 remote uses NEC address `0x00`;
the Chinese 24-key controller uses the extended address `0xEF00`. The receiver
dispatches on `(address, command)`, so the overlapping command bytes do not
collide.

### Control block

| Key | Command | Action |
|-----|---------|--------|
| ON | `0x03` | start recording |
| OFF | `0x02` | stop recording / playback, then LEDs off |
| BRT+ | `0x00` | speed ++ while animating, otherwise brightness ++ |
| BRT- | `0x01` | speed -- while animating, otherwise brightness -- |
| R | `0x04` | solid red |
| G | `0x05` | solid green |
| B | `0x06` | solid blue |
| W | `0x07` | solid white |
| FLASH | `0x0B` | toggle flashing of the current solid colour |
| STROBE | `0x0F` | three-way strobe (same as K8 Strobe+) |
| FADE | `0x13` | hue fade |
| SMOOTH | `0x17` | LEDs off |

### Colour-swatch keys

| # | Button | Command | Action |
|---|--------|---------|--------|
| 1 |  | `0x08` | RGB strobe |
| 2 |  | `0x09` | rainbow |
| 3 |  | `0x0A` | half strobe (blue/red) |
| 4 |  | `0x0C` | BG strobe |
| 5 |  | `0x0D` | GR strobe |
| 6 |  | `0x0E` | demo |
| 7 |  | `0x10` | cyan - magenta strobe |
| 8 |  | `0x11` | magenta - yellow strobe |
| 9 |  | `0x12` | yellow - cyan strobe |
| 10 |  | `0x14` | solid yellow |
| 11 |  | `0x15` | solid cyan |
| 12 |  | `0x16` | solid magenta |

### Brightness

Eight runtime levels, default level 4 (half), minimum 20:

`{20, 54, 87, 121, 154, 188, 221, 255}`

Brightness changes apply only to a steady colour / off state. While any
animation (flash, strobe, fade, rainbow, demo) is active, Next/Previous and
BRT+/BRT- change the animation speed instead.

---

## Recording / playback

Pressing **On** starts recording. The pattern currently on screen is stored as
the first event at `t = 0`, so playback starts with exactly what you were
looking at. Each subsequent colour/effect button is stored with its timestamp,
signal and flashing state (up to 50 events).

Pressing **Off** stops recording, saves the sequence and immediately starts
playback from that `t = 0` seed - the LEDs are not blanked first. Any new
button press during playback stops it.

On ESP32 the Arduino `EEPROM` API is emulated in NVS, so the sequence survives
reboots without a separate flash partition. It is written once when recording
stops, not on every button press, to limit flash wear.

If recording is started while the three-way `Strobeplus` effect is active, the
selected colour pair is stored as the equivalent two-colour strobe so it still
appears as the first playback pattern.

Recording is optional: set `-D ENABLE_RECORDING=0` to remove it (and the NVS
writes) entirely.

---

## Source layout

```
platformio.ini        build configuration (env:esp32c3)
include/Globals.h     pins, NUM_LEDS, brightness, debug macros
include/K8Remote.h    K8 signal constants + IR receiver API
src/K8Remote.cpp      IRremote 4.4.3 NEC receive, command -> signal mapping
include/K8Colours.h   K8 colour/pattern table + renderer API
src/K8Colours.cpp     colour table + FastLED rendering
src/main.cpp          setup/loop and the controller state machine
```

---

## Differences from the ESP8266 original

* Platform is `espressif32` / `esp32c3`; the D1 Mini `espressif8266` env is gone.
* Pins moved to GPIO3 (IR in) and GPIO4 (WS2812 data) - GPIO14/4 were ESP8266
  D-pin aliases and GPIO14 does not exist on the C3.
* `z3t0/IRremote` pinned to **4.4.3** (newer 4.x regresses on ESP32).
* The `ESP8266WiFi.h` include and `WiFi.forceSleepBegin()` call were removed;
  the radio is never initialised and no WiFi stack is linked.
* Serial uses the native USB CDC (`ARDUINO_USB_MODE` / `ARDUINO_USB_CDC_ON_BOOT`).
* `FASTLED_INTERRUPT_RETRY_COUNT` is no longer needed (FastLED uses RMT and
  does not stall interrupts for the whole strip refresh).
* Recordings are stored through the EEPROM emulation in NVS; behaviour is
  otherwise identical.

## Differences from the Attiny original

* WS2812 strip (FastLED) instead of three LEDs switched through transistors.
* `Demo` steps every ~1 s (Attiny used a fixed 10 s); `Fade` is a hue fade.
* Startup does **not** cycle to a new pattern each boot (the Attiny wrote
  `lastPattern` to EEPROM on every power-up); it starts on blue every time.
* Recordings are written once when recording stops, not on every button press.

---

## References

* Original Attiny K8 firmware: `ReceiveIRLRemoteForAttiny` (`tomjuggler/K8_Alternative_Firmware`, branch `master`).
* ESP8266 original: `StickMan_K8_Compatible` (branch `chinese_remote`).
* ESP32-C3 reference: `SmartPoi_ESP32_Single_Colour_Remote` (`include/K8Colours.h`, `src/K8Colours.cpp`).
* IRremote 4.4.3: https://github.com/Arduino-IRremote/Arduino-IRremote/tree/v4.4.3
* FastLED: https://fastled.io