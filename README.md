# NEXUS Touchpad

A magnetic clip-on trackpad for the Sofle. It's a Waveshare 3.5" capacitive touch
LCD (ST7796S display, FT6336U two-finger touch) with its own nice!nano and
battery, and it snaps onto the thumb side of either half.

ZMK main, standalone for now: it connects straight to the computer. It joins
the NEXUS dongle as a third peripheral once touch feels right.

## Status

| Phase | What | State |
| --- | --- | --- |
| 1 | Bench probe: touch logged over USB, display colour bars | done |
| 2 | Own driver: 1 finger moves, 2 fingers scroll, tap clicks, hold right-clicks, tap-drag | pointer confirmed |
| 3 | Pinch → Ctrl + wheel | |
| 4 | Screen UI: scroll strip, backlight dims and sleeps | **this build** |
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
SCLK, MOSI and MISO sit on pins Nordic marks "low frequency I/O only" (up to
10 kHz, to keep noise off the radio). The display runs fine there; if
Bluetooth range ever suffers while the screen redraws, move SCLK and MOSI to
the free fast pins P0.11 and P1.00.

## Bench test

1. Download the `firmware` artifact from the latest Actions run. It holds
   two builds of the same firmware:
   - `nexus_touchpad.uf2`: everyday, no USB logging (use this on battery).
   - `nexus_touchpad_probe.uf2`: logs every touch over USB, for tuning.

   Flash one: double-tap reset, copy the `.uf2` to the drive.
2. Drag a finger on the glass: the pointer moves on the computer.
3. With the probe build, to see what the chip reports: open the nice!nano's
   COM port in a serial terminal (PuTTY, Arduino Serial Monitor). Lines to
   expect:
   - `touch chip answering` (or `not answering`, with the error).
   - `down: x=... y=..., area` each time a finger lands, naming the zone
     it landed in (`area` or `strip`).

Screen colours wrong: red and blue swapped means flip the BGR bit (0x08) in
`madctl`; cyan/magenta/yellow means drop `color-invert`. Noise or black
with the backlight on means check SCLK, MOSI, LCD_CS, LCD_DC and LCD_RST.

**Pointer doesn't move?** Look for `touch chip not answering` in the log:
check SDA (`020`) and SCL (`017`) aren't swapped. Chip answering but no
`down:` lines when you touch: check TP_INT (`008`) and TP_RST (`006`).

## Gestures

| Do | Get |
| --- | --- |
| Drag one finger | Pointer moves |
| Tap | Left click (the button lets go 0.25 s later, in case you touch again) |
| Tap two times | Double click |
| Hold still ≥ 0.55 s, lift | Right click |
| Tap, then within 0.25 s touch again nearby and drag | Drag: one press, held until you lift |
| Drag two fingers | Scroll: content follows the fingers (natural, like the phone app) |
| Tap two fingers | Right click |

**The first finger owns the pointer.** It is followed by its touch ID until
it lifts; a second finger placed beside it and left resting changes
nothing. When the first finger lifts, the one still down takes over from
where it is, with no jump. Two fingers scroll only when they move together.

The pointer is locked while scrolling, including the start: pointer
movement is held back for the first 60 ms of a touch, and while a second
finger hasn't yet shown whether it's resting or scrolling, then dropped if
it turns into a scroll.

Two-finger scroll works best with the fingers ~1.5 cm apart: the FT6336U
struggles to tell two close fingers apart. When it loses one for a moment,
the scroll carries on: a touch that has had two fingers stays a scroll until
every finger lifts. The serial log prints `up: 2 finger(s) at most, count
changed N time(s)` after each touch; a big N means the chip kept losing a
finger.

Same rules and timings as the NEXUS Remote phone app. The engine is
`src/gestures.c`, plain C with a host test in `tests/` that CI runs.
Speed, acceleration and scroll distance are Kconfig settings in `Kconfig`
(`CONFIG_NEXUS_TRACKPAD_*`); set them in the shield's `.conf` to tune.
Pointer going the wrong way: add (or remove) `inverted-x` / `inverted-y`
on the trackpad node in the overlay, and turn the screen to match with
`madctl`. Held with the cable at the bottom, neither flip is needed.
Wheel-style scrolling instead of natural: set
`CONFIG_NEXUS_TRACKPAD_NATURAL_SCROLL=n`.

### What the driver does about a noisy chip

- **Repeated reports are skipped.** The 10 ms poll and the interrupt can both
  read before the chip has a new report. A repeat would be a zero step and
  then a double one, and acceleration would make the pointer lurch.
- **Garbage frames are dropped:** a point count over two, touch ID 15, or a
  lifted point never reaches the gestures.
- **Leaps are ignored.** With two fingers close together the chip can
  report one point that jumps to the other finger, or halfway. A step over
  ~6 mm in one report, far beyond the step before it, is not a finger: the
  pointer stays put. Frames reporting only the other finger are waited out
  the same way.
- **A failed read is not a lift.** The driver retries; only five failures in
  a row count as nothing down. A fake lift would click or drop a drag.

## Screen

```
+---+----------------------------+
| ^ |                            |
|   |                            |
| s |        touch area          |
| t |        (pointer)           |
| r |                            |
|   |                            |
| v |                            |
+---+----------------------------+
             cable
```

Held with the cable at the bottom. Drawn once at boot in the NEXUS colours.

- **Touch area**: all the gestures above.
- **Strip** (left edge, full height, 40 px ~ 6 mm): one finger dragged up
  or down scrolls, in the same direction as two-finger scroll. Width and
  side are `UI_STRIP_W` / `UI_STRIP_X` in `src/layout.h`.

A lone finger belongs to the zone it lands in, so sliding off the strip into
the area keeps scrolling. Two fingers are always a two-finger gesture, even
if one landed on the strip. The zones and the drawing share one layout,
`src/layout.h`.

Backlight: 70% while in use, dims to 10% after 15 s without a touch, off
after 45 s, and the panel switches off with it (it keeps the picture). Any
touch brings both back. All four numbers are Kconfig settings
(`CONFIG_NEXUS_TOUCHPAD_BL_*`, `_DIM_AFTER_S`, `_OFF_AFTER_S`).

## Firmware layout

```
config/west.yml                      ZMK pinned to one commit
build.yaml                           what CI builds
config/boards/shields/nexus_touchpad shield: pins, touch and display nodes
src/trackpad.c                       FT6336U -> mouse events for ZMK
src/gestures.c                       gesture rules (tests/gestures_test.c)
src/ft6336_frame.h                   touch frame parsing (tested too)
src/ui.c, src/layout.h               screen, zones, backlight timeout
dts/bindings, Kconfig, zephyr/       this repo as a Zephyr module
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
