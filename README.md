# NEXUS Touchpad

A magnetic clip-on trackpad for the Sofle. It's a Waveshare 3.5" capacitive touch
LCD (ST7796S display, FT6336U two-finger touch) with its own nice!nano and
battery, and it snaps onto the thumb side of either half.

ZMK main, standalone for now: it connects straight to the computer. It joins
the NEXUS dongle as a third peripheral once touch feels right.

## Status

| Phase | What | State |
| --- | --- | --- |
| 1 | Bench probe: stock `focaltech,ft5336` driver, every touch logged over USB | **this build** |
| 2 | Own driver module: 1 finger moves, 2 fingers scroll, tap clicks | next |
| 3 | Pinch → Ctrl + wheel | |
| 4 | Screen UI: scroll strip, soft L/M/R buttons, backlight dims and sleeps | |
| 5 | BLE, battery, idle current | |
| 6 | NEXUS third peripheral (`zmk,input-split`) | |

## Wiring

![Wiring](hardware/wiring.png)

Match the display wires by the labels printed on its cable/board, not by
connector position. Board label `006` is P0.06 in ZMK, `115` is P1.15.

| Display | nice!nano | | Display | nice!nano |
| --- | --- | --- | --- | --- |
| VCC | VCC (3.3 V) | | GND | GND |
| TP_SDA | P0.20 | | TP_SCL | P0.17 |
| TP_INT | P0.08 | | TP_RST | P0.06 |
| SCLK | P0.02 | | MOSI | P0.29 |
| MISO | P0.31 | | LCD_CS | P1.13 |
| LCD_DC | P1.11 | | LCD_RST | P0.24 |
| LCD_BL | P0.22 | | SD_CS | P1.15 |

Power: battery + → slide switch → B+, battery − → B−. Reset button between
RST and GND. Leave RAW unused, and tape off the display's 3V3 wire (#2).
Phase 1 only uses the six touch wires plus VCC/GND, and LCD_BL. The bench
build drives LCD_BL high, so the backlight glowing proves the panel has
power; the screen shows no image yet.

SCLK, MOSI and MISO sit on pins Nordic marks "low frequency I/O only" (up to
10 kHz, to keep noise off the radio). Touch doesn't care. Decide before the
display phase whether to move SCLK and MOSI to the free fast pins P0.11 and
P1.00.

## Phase 1: bench probe

1. Download `nexus_touchpad_probe` from the latest Actions run and flash it
   (double-tap reset, copy the `.uf2` to the drive). USB power only, no
   battery yet.
2. Open the nice!nano's COM port in any serial terminal (PuTTY, Arduino
   Serial Monitor).
3. Touch the glass. You should see:
   - `input event: dev=touch@38 ... type= 3 code=  0 value=...` (X) and
     `code=  1` (Y), then `type= 1 code=330 value=1` (finger down) and
     `value=0` when it lifts.
   - `ft5336: points: 1, ...` with one finger, `points: 2` with two. That
     second number is what two-finger scroll and pinch are built on.
4. Check: X and Y run 0-319 and 0-479 across the glass, and which corner is
   (0, 0). The driver phase uses this.

The screen shows five bands at boot, top to bottom red, green, blue, white,
black (`src/display_test.c`). Red and blue swapped means flip the BGR bit in
`madctl`; cyan/magenta/yellow means drop `color-invert`; noise or black with
the backlight on means check SCLK, MOSI, LCD_CS, LCD_DC and LCD_RST.

Nothing moves on the computer in this phase. ZMK ignores absolute positions;
phase 2 turns them into mouse movement.

**No log lines at all?** Check SDA/SCL aren't swapped and that the module
gets 3.3 V. A log line saying the I2C device isn't ready, or a NACK, means
the chip isn't answering at 0x38.

## Firmware layout

```
config/west.yml                      ZMK pinned to one commit
build.yaml                           what CI builds
config/boards/shields/nexus_touchpad shield: pins, touch node, probe config
```

ZMK is pinned in `config/west.yml` and `.github/workflows/build.yml`. Bump
both together, on purpose.

## Hardware

- `hardware/case/`: case v7.2 for the KP-603048 battery (STL, STEP, the
  generating script), Sofle shells with magnet pockets, magnet test coupons.
  Its `README_v7_2.md` has the print and assembly notes.
- `hardware/display/`: Waveshare's 3D model and drawing for the display.
- `hardware/sofle/`: the original Sofle right shell the magnet pockets were
  cut into.
