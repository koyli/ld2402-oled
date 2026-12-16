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
