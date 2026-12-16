# LD2402 presence display

Shows what an HLK-LD2402 24GHz presence radar sees on a 128x64 SSD1306 I2C OLED.
Runs on a Seeed XIAO ESP32S3 or a Lolin C3 Mini.

**Status:** working on the XIAO ESP32S3. The Lolin C3 Mini build compiles but has not
been tested on hardware. The radar's data frame layout is inferred, not taken from a
datasheet (see `src/ld2402.h`), but frame length, state and distance look right on a
real radar.

## Wiring

| Module pin | XIAO ESP32S3 | Lolin C3 Mini |
|---|---|---|
| OLED VCC, radar 3V3 | 3V3 | 3V3 |
| OLED GND, radar GND | GND | GND |
| OLED SDA | D4 | GPIO8 |
| OLED SCL | D5 | GPIO10 |
| Radar TX | D7 | GPIO20 |
| Radar RX | D6 | GPIO21 |

This is for the 3.3V LD2402. The LD2402G version can run from 5V.

## Standalone light, no microcontroller

The radar's OUT pin goes high (3.3V) when someone is there, so it can switch a 5V LED
strip by itself. Built and working with an IRLZ44N.

```
USB-C 5V -- fuse --+-- strip +
                   +-- MCP1700 -- 3.3V -- radar 3V3

strip - ------------- MOSFET drain
radar OUT -- 100R --+-- MOSFET gate
                    +-- 100k -- GND

USB-C GND ----------- MOSFET source, radar GND, MCP1700 GND
```

| Part | Notes |
|---|---|
| USB-C breakout | Needs 5.1k resistors on CC1 and CC2, or a C-to-C cable gives no power |
| Resettable fuse | Bourns MF-R135 for a strip drawing 0.5 to 1 A, MF-R075 below that |
| MCP1700-3302E | 3.3V regulator, 6V maximum input. 1uF on input and output, plus 10 to 47uF on the output |
| IRLZ44N | Logic-level MOSFET, not specified at a 3.3V gate but fine up to about 1 A. The tab is connected to the drain. An AO3400 is a better match |
| 5V COB strip | Single colour, up to about 1 A |

- OUT is the one pin on the radar's main connector that the display doesn't use. Check
  it with a meter: published pin numbers disagree.
- With the strip on, the MOSFET should have under 0.1V between drain and source. If it
  is over 0.3V or the MOSFET gets hot, it isn't switching on fully.
- A 2N7000 is too small for a strip.
- The light comes on in daylight too, as there is no light sensor.
- To tune the radar, connect it to the display and calibrate. The thresholds are saved
  in the radar.

## What testing showed

Results from one radar in one room:

- It detects someone sitting still, but usually reports "moving". That is why the
  display only shows PRESENT.
- Distance is rough: typically a few tens of centimetres out, sometimes a metre.
- Its serial data reports NOBODY about 35 seconds after you leave. OUT seemed to take
  about a minute (not timed).
- An empty room gave no false detections in a short test.
- It sees people well outside its 120 degree cone at close range.
- It did not see someone waving in the room directly below.

## Build and flash

```
pio run -e xiao -t upload -t monitor
pio run -e c3mini -t upload -t monitor
```

## Use

Short press BOOT to change screen:

1. Present / nobody, smoothed distance, approaching or moving away
2. Signal energy in 16 distance zones
3. Distance over the last 64 seconds
4. Radar firmware, mode and speed

Hold BOOT for 2 seconds to calibrate. You get 30 seconds to leave the room, and the
new thresholds are saved to the radar.

The OLED turns off after 30 seconds with nobody there (`SCREEN_OFF_MS`).

## Parser test

```
g++ -Wall -Wextra -o /tmp/parser_test test/parser_test.cpp && /tmp/parser_test
```

## Credits

Protocol details come from
[hlk_ld2402_esphome](https://github.com/Mc-Joung/hlk_ld2402_esphome).

## Licence

MIT, see [LICENSE](LICENSE).
