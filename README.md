# NEXUS Touchpad

![NEXUS Touchpad between the two Sofle halves, showing the control center](docs/photos/setup_top.jpg)

A clip-on trackpad for the Sofle. It's a Waveshare 3.5" capacitive touch
LCD (ST7796S display, FT6336U two-finger touch) with its own nice!nano and
battery, and it drops onto two T-rails on the thumb side of either half
(case v11.4) and lifts straight off.

ZMK main. On its own it connects straight to the computer, over Bluetooth
or USB; or it joins the NEXUS dongle as a third peripheral beside the
halves ("With the NEXUS dongle (optional)" below). The dongle firmware
also works without the dongle: a USB cable, or five Bluetooth profiles of
its own (a computer, a TV), chosen on its Output screen, so it is the one
to keep. Switching between the two firmwares is a reflash, then holding
the Bluetooth or Dongle tile 1 s.

<table><tr>
<td><img src="docs/photos/game_pad_hand.jpg" alt="The game pad page in use on the right half" width="260"></td>
<td><img src="docs/photos/apps_right_half.jpg" alt="The shortcut pad's Apps page on the right half" width="260"></td>
<td><img src="docs/photos/developer_setup.jpg" alt="The Developer page between the two halves" width="260"></td>
</tr></table>

The pictures of the build (`docs/photos/`) are AI-generated product images
based on photos of the real build and its screens; details may differ
slightly from the real thing. `docs/screens/` has the exact screens.

![The screens: trackpad, scrolling, left-handed with low battery, control center, settings, shortcut pad](docs/screens/overview.png)

More in `docs/hero/graphite/` and `docs/hero/black/`, one set per case
colour, rendered from the v11.4 case: every screen on the glass, the
shortcut pad's pages, the jog dial and game pad, and the USB-C end with the
port, reset button and power switch in place. `tools/render_hero.py`
renders them from the case STL and the screen pictures, no 3D package
needed: `python tools/render_hero.py hardware/case/nexus_touchpad_case_v11_4.stl`
(add `black` or `graphite` for one colour only).

## Status

| Phase | What | State |
| --- | --- | --- |
| 1 | Bench probe: touch logged over USB, display colour bars | done |
| 2 | Own driver: pointer, taps, drag, two-finger scroll | done on the glass |
| 2b | Natural scroll: smooth (1/16 notch), axis lock, momentum | done on the glass |
| 3 | Pinch → Ctrl + wheel (zoom) | done on the glass |
| 4 | Screen UI: trackpad, control center, settings, strip, brightness | done on the glass |
| 4b | Middle click on the strip, left-handed strip, low-battery pill | done on the glass |
| 4c | Shortcut pad: four pages of 12 keys, top left pull | done on the glass |
| 4d | Game pad page, palm guard on the bottom edge | done on the glass |
| 4e | Jog dial page: scroll, tabs, volume, zoom | done on the glass |
| 4f | Editable shortcuts: an editor on the glass, or Anastasia UI over USB or Bluetooth | done on the glass |
| 4g | TV remote page (Android TV keys) and its keyboard | done on the glass |
| 4h | The song playing, and pages that follow the app in front | done on the glass |
| 4i | Music screen: the song's cover, its place, the volume, a wave or ring that moves with it | done on the glass |
| 4j | The time on the trackpad, the dashboard, faster pages | done on the glass |
| 5 | Bluetooth, battery level, screen and deep sleep | done on the glass |
| 6 | NEXUS dongle third peripheral (`zmk,input-split`), optional | done on the glass |
| 7 | The dongle firmware without the dongle: USB, five Bluetooth profiles, the Output screen | done on the glass |

Standalone is the default; the dongle is opt-in on both sides (below).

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

> **Building your own? Keep the display's wires short.** SCLK, MOSI and MISO
> (P0.02, P0.29, P0.31) are pins Nordic marks "low frequency I/O only", up to
> 10 kHz, to keep noise off the radio. The screen runs far above that: 32 MHz
> in the standalone firmware, 16 MHz in the dongle firmware. Both are clean on
> the one built here; another board or longer wires may not be.
>
> If Bluetooth stutters, drops or loses range while the screen redraws:
>
> 1. Standalone: set `mipi-max-frequency` to `<16000000>` in
>    `nexus_touchpad.overlay`, and take its `nordic,drive-mode` line out, as
>    the dongle firmware does.
> 2. Still there: move SCLK and MOSI to the free fast pins P0.11 and P1.00, on
>    the board and in the overlay's `pinctrl`.

## Bench test

1. Download from the [latest release](https://github.com/vaibhav8600-rgb/nexus-touchpad/releases/latest)
   (or the `firmware` artifact of an Actions run) one of two builds of the
   same firmware:
   - `nexus_touchpad.uf2`: everyday, no USB logging (use this on battery).
   - `nexus_touchpad_probe.uf2`: logs every touch over USB, for tuning.

   Flash one: double-tap reset, copy the `.uf2` to the drive.
2. Drag a finger on the glass: the pointer moves on the computer.
3. With the probe build, to see what the chip reports: open the touchpad's
   COM port (USB ID 1D50:615F) in a serial terminal (PuTTY, Arduino Serial
   Monitor); close anything else holding it first. Lines to expect:
   - `touch chip answering` (or `not answering`, with the error).
   - `down: x=... y=... w.. a.., area, rate setting 120 Hz` each time a
     finger lands, naming the zone it landed in (`area`, `strip`, `corner`
     or `control center`).
   - `page drawn in N ms` each time a whole page has been drawn.
   - `n=2  0:(x,y) w.. a..  1:(x,y) w.. a..` for every report: what the
     chip sees, finger by finger. Two fingers that come through as `n=1`
     with a bigger `a` than one finger alone are being merged by the chip.

Screen colours wrong: red and blue swapped means flip the BGR bit (0x08) in
`madctl`; cyan/magenta/yellow means drop `color-invert`. Noise or black
with the backlight on means check SCLK, MOSI, LCD_CS, LCD_DC and LCD_RST.

**Pointer doesn't move?** Look for `touch chip not answering` in the log:
check SDA (`020`) and SCL (`017`) aren't swapped. Chip answering but no
`down:` lines when you touch: check TP_INT (`008`) and TP_RST (`006`).

**Screen stopped?** The touchpad restarts itself: at once after a crash, within
some 20 seconds if the screen no longer draws or the touches are no longer
read. No setting is lost. A probe build then says why in its log, twice, a few
seconds after the start: `restarted: the screen stopped on page 8, up 11 s` or
`restarted: crash 0 at 0x... from 0x...`. Please open an issue with that line.
(The bootloader may use the memory it is kept in; then there is no line.)

After a flash, or the reset button, it also restarts once on purpose, which
takes half a second: the bootloader starts new firmware without a real reset.

## Gestures

| Do | Get |
| --- | --- |
| Drag one finger | Pointer moves |
| Tap | Left click (the button lets go 0.25 s later, in case you touch again) |
| Tap two times | Double click |
| Hold still ≥ 0.55 s, lift | Right click |
| Tap, then within 0.25 s touch again nearby and drag | Drag: one press, held until you lift |
| Drag two fingers | Scroll, as a mouse wheel: down goes down. Settings > Natural scrolling turns it round, so the content follows the fingers |
| Flick two fingers | Scroll keeps gliding and slows down; a touch stops it |
| Spread / pinch two fingers | Zoom in / out (Ctrl + wheel) |
| Tap two fingers | Right click |
| Tap the scroll strip | Middle click (open a link in a new tab, close a tab) |
| Pull down from the top right corner | Control center |
| Pull down from the top left corner | Shortcut pad |

**Scroll** goes out in the host's smooth-scroll units (16 per notch on
Windows and Linux), so the page moves with the fingers instead of jumping a
notch at a time. A scroll that starts mostly vertical stays vertical, and
mostly horizontal stays horizontal; a diagonal start scrolls both ways. One
notch (3 lines on Windows) per 20 px (~3 mm) of finger to start with, a
little quicker than a laptop; Settings' Scroll speed changes it. On macOS, which
doesn't set the smooth-scroll multiplier, turn
`CONFIG_ZMK_POINTING_SMOOTH_SCROLLING` off or scrolling is 16x too fast.

**Zoom** holds Ctrl (a processor in the keymap turns the pinch's spare
button into `&kp LCTRL`) and sends one wheel notch per 24 px change in the
gap between the fingers (`CONFIG_NEXUS_TRACKPAD_ZOOM_PX`): browsers,
editors and image viewers zoom one step per notch.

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

**Palm guard**: the bottom ~6 mm (`UI_PALM_H`, 40 px) faces the keyboard,
where a thumb rests. A touch that lands there is dropped for as long as it
stays down: it points, clicks, scrolls and wakes nothing, and doesn't turn
another finger's pointing into a two-finger gesture. The FT6336U reports
no contact size (weight and area always read 0), so where a touch lands is
the tell. The strip keeps its whole length, the control center and the
shortcut pad take the edge too, and Settings has a switch for it
(`CONFIG_NEXUS_TRACKPAD_PALM_GUARD` sets the default, on).

Same rules and timings as the NEXUS Remote phone app. The engine is
`src/gestures.c`, plain C with a host test in `tests/` that CI runs.
Pointer speed, scroll speed, natural scrolling and tap to click are on the
Settings page; acceleration, zoom distance and long press are Kconfig
settings (`CONFIG_NEXUS_TRACKPAD_*`), set in the shield's `.conf`.
Pointer going the wrong way: add (or remove) `inverted-x` / `inverted-y`
on the trackpad node in the overlay, and turn the screen to match with
`madctl`. Held with the cable at the bottom, neither flip is needed.

### What the driver does about a noisy chip

- **One read per report.** At start the driver asks the FT6336U for 120
  reports a second (`CONFIG_NEXUS_TRACKPAD_REPORT_HZ`) and an INT pulse per
  report, and reads on each pulse, so no report is missed or read twice.
  Measured on this panel (2026-12-07, 1438 reports): one every 13.4 ms, so
  ~75 Hz, the same as before the setting. That is the chip's own scan rate,
  and the most real touch data there is; USB and BLE pass it on as is.
  Pointer acceleration goes by finger speed per 10 ms, so it feels the
  same at any rate: the finger's own speed over two reports, one gain for
  both axes. Not by the report's size, which surged the pointer on the
  chip's lumpy steps and bent diagonals. A stroke's held-back start (the
  60 ms wait for a second finger) goes out over a few reports, not in one
  leap: replayed strokes, start jump 5x a normal step -> 1.3x. A 1 px
  turn waits for the next report, which confirms or cancels it, so the
  chip's +-1 px noise doesn't shiver the pointer. One report counts for at
  most twice the recent speed: the chip's catch-up after a stall moves in
  full but doesn't spike the gain (four logs: biggest leap 486 -> 101
  counts). The probe build's `down:` lines show the rate setting the chip
  took.
- **Repeated reports are skipped.** The 10 ms poll and the interrupt can both
  read before the chip has a new report. A repeat would be a zero step and
  then a double one, and acceleration would make the pointer lurch.
- **Garbage frames are dropped:** a point count over two, touch ID 15, or a
  lifted point never reaches the gestures.
- **Fingers are tracked by position.** Recorded on this panel: with two
  fingers down the chip reports both in only about one report in four; the
  rest carry one finger, and which one alternates. Its IDs can swap too.
  The tracker remembers where both fingers were and gives each point the
  ID of the nearer one (`ft6336_track`); a second finger only appears when
  the chip reports two at once.
- **Ghost reports are skipped.** Two fingers also light the crossings of
  their rows and columns, and the chip now and then reports one: two points
  sharing an exact x or y. Real fingers practically never do (5 of 1266
  recorded two-point reports, all ghosts), so such a report is dropped.
- **A touch nobody made is dropped.** With no hand near, the chip now and
  then reports one point for a single scan (13 ms), at the same few places:
  recorded and filmed opening the music screen from the dashboard by itself.
  A touch with none in the 1.5 s before it waits for its second scan
  (`ft6336_lone`). A tap that light does nothing the first time and works the
  second. The probe log says `one scan only, ignored: x=... y=...`.
- **Deciding what two fingers are doing**, tuned on recorded touches: they
  scroll when they move together, even if one starts ~50 ms late; a pinch
  needs the gap to change clearly more than they move together; a finger is
  resting only after staying still, and being reported, for 120 ms; and a
  second finger that the chip stops reporting before any of that was decided
  was merged into the first, so the touch scrolls. Replaying the recorded
  touches, 70 of 72 two-finger slides scroll with the pointer still (was 52).
- **Two-finger gestures use last known positions.** A scroll is the
  average movement of both fingers, each at its last reported position, so
  a skipped finger's movement arrives when it's reported again rather than
  being lost. The pointer moves only on its own finger's reports, and the
  other finger takes over only after the first has been unreported for
  100 ms (the chip skips a finger for up to ~8 reports).
- **Leaps are held one report.** With two fingers close together the chip
  can report one point that jumps to the other finger, or halfway. A step
  over ~6 mm in one report, far beyond the step before it, waits for the
  next report: if that carries on the same way, it was a fast flick and
  all of it moves; if it stays put or comes back, it was a merge or a
  ghost and the pointer stays put. Frames reporting only the other finger
  are waited out the same way.
- **A failed read is not a lift.** The driver retries; only five failures in
  a row count as nothing down. A fake lift would click or drop a drag.

## Screen

```
+--------------------------------+
|           ( Scroll )      ---- |  pill only while scrolling; pull bar
+--+-----------------------------+
|^ |                             |
|  |                             |
|s |          VAIBHAV            |
|t |            TECH             |
|r |                             |
|  |                             |
|v |                             |
+--+-----------------------------+
             cable
```

Held with the cable at the bottom. The trackpad wears the NEXUS Remote
app's dark look (indigo night, magenta, cyan and mint glows, frosted
glass, dithered); the control center and settings use Apple's dark palette
and type sizes (the 3.5" panel has an original iPhone's pixel density),
anti-aliased text and rounded corners. A screen is drawn whole only when it
changes; after that only the parts that change are redrawn.

The pictures in `docs/screens/` come from `tools/render_screens.py`, a
Python copy of `src/ui.c`'s drawing: re-run it after changing a screen.

**On its side** (Settings: Orientation, Left or Right for where the cable
is): the screen turns to 480 x 320 and every page is laid out for it, the
touch turning with it, so pointing, scrolling, the strip, the corners and
the palm guard all go by the screen as you hold it. The control center
has three columns with the brightness slider in the middle, Settings two,
the shortcut pad four keys a row, the game pad is held like a controller,
and the jog dial sits on the right with its modes down the left
(`docs/screens/landscape/`).

![The screens on their side: trackpad, control center, settings, shortcut pages, jog dial and game pad](docs/screens/overview_landscape.png)

- **Nothing else on top**: the connection, battery and NEXUS live only in
  the control center. A short bar in the top right corner marks where to
  pull it down from, and a dark glass pill at the top says `Scroll`, `Zoom`
  or `Drag` only while that's happening.
- **The time and date** sit under the top left bar, on the music screen too,
  once a computer has said what they are (through the NEXUS dongle, below).
  The touchpad counts on from there by itself, whatever its output, until it
  restarts. Each minute redraws only that corner.
- **Low battery**: at 10% or less on battery, the pill turns red and says
  `Battery 9%` whenever it isn't showing a gesture.
- **Touch area**: all the gestures above, with the VAIBHAV TECH mark faint in
  the middle.
- **Corners**: a short bar in each top corner. Pull one finger down 40 px
  from the right one for the control center, from the left one for the
  shortcut pad (each 120 x 40 px, ~18 x 6 mm). A finger landing there
  doesn't point or tap; the corners win over the strip's top end.
- **Strip** (left edge, 40 px ~ 6 mm touch zone, drawn as a thin capsule):
  one finger dragged up or down scrolls, in the same direction as
  two-finger scroll; its arrows and grip turn mint while you use it.
  A quick tap on it is a middle click (open a link in a new tab, close a
  tab). Settings' Left-handed switch puts it on the right edge. Width is
  `UI_STRIP_W` in `src/layout.h`.

### Control center

Pull one finger down from the top right corner (the short bar), as on an
iPhone. NEXUS, the connection and the battery run along its top. Swipe up
anywhere or tap an empty spot to close it; it also closes when the screen
dims.

| Tile | Shows | Tap |
|---|---|---|
| Bluetooth | profile 1-5, Connected / Not connected / Ready to pair | next profile; hold 1 s: forget this profile's device, so another can pair |
| Battery | percent, a bar, plugged in or on battery | the [dashboard](#dashboard) |
| Brightness | slider, drag up or down | - |
| Output | USB or Bluetooth (the dongle firmware: where the input goes) | switch between them (the dongle firmware: the Output screen, below) |
| Screen off | | backlight and panel off now; a touch wakes it |
| Shortcuts | | the shortcut pad (from it, `Trackpad`: back) |
| Settings | | the Settings page |

### Shortcut pad

![The shortcut pad's four pages, the jog dial and the game pad](docs/screens/shortcut_pad.png)

A Stream Deck on the glass: pull down from the top left corner, the mirror
of the control center's, or tap Shortcuts in the control center. Pages of 12 keys;
swipe left for the next page, right for the one before, right from the
first back to the trackpad. From any page, swipe up to go straight back,
as the control center closes. The dots at the bottom show where you are (the
trackpad is the first). A key darkens while pressed and fires when the
finger lifts, so sliding off cancels it. The corner still pulls the control
center down, and the pad stays up when the screen dims. The low-battery
warning shows at the top, as on the trackpad.

The pink note at the top right of every page opens the [music
screen](#music). Beside it is the song playing, which opens the music screen
too, or with no song the time, which opens the [dashboard](#dashboard).

| Page | Keys |
|---|---|
| Everyday | copy, paste, undo, redo, screenshot, clipboard history, emoji, task view, desktop, Explorer, lock, mute mic |
| Media | play/pause, previous, next, volume -/+, mute, stop, Spotify, YouTube, Netflix, Media Player, sound settings |
| Apps | Chrome, Edge, VS Code, Terminal, Notepad, Calculator, Mail, Slack, Teams, WhatsApp, Task Manager, Windows Settings |
| Developer | VS Code: build, run, debug, stop, terminal, search, comment, format, Git, commands, go to file, rename |
| Dial | see below |
| Game pad | see below |

**Changing the keys**, no reflashing, two ways. Both keep the change
through restarts, deep sleep and firmware updates.

- **On the glass**: hold a button for about half a second and **Edit
  button** opens: a live preview of it and what it does, `Remove`, and four
  tabs. **Action**: a *built-in shortcut* (the pad's own, which fills in the
  label, icon and colour too), a *key combo* (Ctrl, Shift, Alt and Win, then
  a key from letters, numbers and signs, F1-F24, media or navigation), or an
  *app or link* typed on an on-screen keyboard. **Icon**: pages of the
  built-in icons and your own, Small, Normal or Large. **Colour**: the
  button's twelve, or the title's (white, black and the twelve). **Label**: an
  on-screen keyboard, 11 characters. Nothing changes until `Done`; `Cancel`
  or a swipe up leaves it as it was, and `Done` won't take a button with no
  label or nothing to send. Hold an empty place to add a button from the
  built-in ones (then hold it to change it).

  ![The button editor: Action, Icon, Colour, Label, Key combo, App or link](docs/screens/editor.png)
- **The web editor**, for anything else: plug the touchpad into the
  computer with USB and open [Anastasia UI](https://anastesia-ui.vercel.app)
  in Chrome or Edge (they can talk to USB serial ports; Firefox and Safari
  can't). On its connect screen choose "Edit its shortcut buttons", then
  Connect over USB and pick the touchpad. Every page and button is there: rename a
  page, change a label (11 characters), an icon and its size, the button's
  and the title's colour, add, move or
  remove buttons, upload up to 24 icons of your own from any image, white
  like the built-in ones or in their own colours (kept in a flash area of
  their own that reflashing leaves, never in the repo, so a brand's logo
  stays yours), and set what each sends: a key combo (press it, or tick
  Ctrl/Shift/Alt/Win, as Windows keeps Win+letter from the browser), a
  media key, or an app or link typed into Windows' Run box (Win+R) and
  entered (`chrome`, `https://...`, `spotify:`). Save sends it all;
  Reset to defaults brings back the pages below. It works in dongle mode
  too: the USB cable is only for the editor.
- **Wirelessly** (on the NEXUS dongle): on the touchpad, Settings >
  **Edit from PC** opens a two-minute window and shows a 6-digit code; in
  Anastasia choose Connect over Bluetooth, pick NEXUS Touchpad and enter
  the code. The computer connects beside the dongle's link and never pairs
  (a bond would make ZMK's split code reconnect to it instead of the
  dongle), so the code is the lock: three wrong tries close the window, two
  idle minutes drop the computer, and the link itself isn't encrypted. One
  visit over USB first lets Anastasia keep the built-in icons, so Bluetooth
  only fetches your own. `src/editor_ble.c` explains the two things it puts
  right in ZMK's split code after a computer leaves.

  ![Edit from PC](docs/screens/edit_from_pc.png)

Apps open only if they're installed; typing assumes a US keyboard layout.
The pages a new touchpad starts with, and what Reset brings back, are in
`src/shortcuts.c`. Icons are drawn by `tools/gen_icons.py` into
`src/icons_aa.h`; add new ones at the end, as saved buttons keep their
icon's number. Re-run `tools/render_screens.py` for the pictures.

The editor speaks a line protocol on its own USB serial port (described at
the top of `src/deck.c`; `src/deck_text.c` parses it, tested by
`tests/deck_test.c`). Logging builds (`_probe`) have two serial ports: the
log and the editor's.

### Jog dial

![The jog dial](docs/screens/dial.png)

The page before the game pad: a holographic HUD on a blueprint grid, in
each mode's own colours (Scroll cyan, Tabs violet, Volume green, Zoom
amber). Turn it with one finger anywhere on the rings: the segment under
the finger lights up and the ones behind it fade like a trail, and the
readout top right shows the angle. Tap the glowing core, or a mode's name
underneath, to change mode.

| Mode | Turning clockwise / anticlockwise |
|---|---|
| Scroll | scroll down / up, smoothly (a notch per 15 degrees); a flick keeps it gliding |
| Tabs | next / previous tab (Ctrl+Tab), a click per 30 degrees |
| Volume | louder / quieter, a click per 15 degrees |
| Zoom | in / out (Ctrl + wheel, as the pinch), a notch per 20 degrees |

Touch the ring to stop a glide. Through the dongle the scroll and zoom go
as the trackpad's own, and Tabs and Volume as keys, the way the shortcut
pad's do. Angles are integer maths in `src/dial.h`, checked by the host
test.

### Game pad

![The game pad: resting, holding Left, holding A](docs/screens/game_pad.png)

The page after the jog dial: swipe left past it. Drawn the way
Apple draws on-screen game controls: monochrome glass lit from above, a
round D-pad whose held quarter lights up, A and B that flash white while
held, and Games, Back and Start as small round icons. The line under the
title says whether the NEXUS dongle is connected. A button is held as long
as a finger is on it, two at once (D-pad and A), and a finger rolls from
one D-pad direction to the next, as on a console. Swipe from anywhere else
on the page to turn it or go back, as on the others.

| Button | With the NEXUS dongle | On its own |
|---|---|---|
| D-pad | up, down, left, right | arrow keys |
| A | rotate | X |
| B | drop | Z |
| Games | opens the Game Center | (dim) |
| Back | back, leaves a game | Esc |
| Start | select; pause, resume, restart in a game | Enter |

Through the dongle they are NEXUS actions, the verbs the keyboard's game
layer sends, so they play the dongle's games and never reach the computer.
On its own the touchpad sends the keys instead, an emulator's usual
defaults. The table is `PAD_BUTTONS` in `src/gamepad.h`; after changing it,
re-run `tools/gen_deck_dtsi.py` for the dongle's side.

### TV remote

![The TV remote, its keyboard, and the Output screen](docs/screens/tv_remote_keyboard_output.png)

The page after the game pad: an Android TV remote in the same glass.
Power, Search, Menu and Keyboard at the top; the D-pad with **OK** in its
core; Back, Home and Play/Pause; then volume down, mute and up. A button is held as
long as the finger is, so a held arrow keeps moving on the TV, and a
finger rolls from one direction to the next. The line under the title
says where the keys go (a Bluetooth profile, USB or the dongle). The
trackpad itself is a pointer on Android TV too.

**Keyboard** opens the button editor's keyboard for typing into the TV (a
search box, a password field): each key goes as it is tapped, with
shift, the 123 layer, Backspace, the arrows and Enter. Above it an echo of
what was typed since the last Enter. `< Remote` goes back.

They are the keys any Bluetooth remote or keyboard sends Android TV
(`REMOTE_BUTTONS` in `src/remote.h`): the arrows, Enter, Application for
Menu, and the media keys Power, AC Search, AC Back, AC Home, Play/Pause,
Volume and Mute. Pair the TV on a Bluetooth profile of its own (below):
through the dongle, Power, Search, Back and Home (media codes above 0xFF)
only work if the dongle is built with ZMK's full consumer range.

### Music

![The music screen in two songs' colours, upright and on its side](docs/screens/music.png)

The page after the TV remote; or tap the pink note, or the song's name, on any
shortcut page. The cover of what is playing on the PC with a record behind it,
title, artist and album, how far it is, back, play and next, and the PC's volume. The
whole screen takes its colours from the cover. (The two covers in the picture
were drawn for it.)

- The colours come at once, the cover after some two seconds, and a sharper
  one, four times the pixels, takes its place some seven later: it travels in
  small pieces over the keyboard's own radio link, and stands aside while the
  pointer is moving.
- The volume follows the finger from where it was, 2% a step, as Windows
  steps; touching the bar alone never jumps it.
- **Tap the cover** for what moves with the song: a flowing wave behind the
  keys, a ring round play, or neither. The touchpad remembers it.
- The time, top left, opens the [dashboard](#dashboard).
- Down the side: the trackpad, this page, the shortcut page you came from,
  and Settings.
- The line under the title shows the place in the song and can't be dragged:
  a keyboard has no key for that.

![The wave and the ring, moving with a beat](docs/screens/music_wave.gif)

The wave and the ring follow what you hear: the companion listens to what the
PC plays and says some twenty times a second how loud its low, middle and high
notes are. Only those three numbers leave it, never the sound. The low notes
move the slow curve and the top of the ring, the high ones the quick curve and
the bottom. Paused, or without the companion, it lies calm. It runs only while
this page is lit, and through the dongle it stops while a pointer moves.
Bluetooth headphones play a little late, so there the wave can be a moment
ahead.

The song, its cover and the volume need the NEXUS companion on a Windows PC,
the one the touchpad's input goes to: through the dongle, by USB or by
Bluetooth ([below](#with-the-nexus-dongle-optional)). Without it the
keys and the volume still work, over USB and Bluetooth too, as any keyboard's
media keys do; the volume bar then rests in the middle and springs back.

### Dashboard

![The dashboard in its five themes, upright and on its side](docs/screens/dashboard.png)

The last page; or tap the battery in the control center, or the time on a
shortcut page or the music screen.

| Card | Shows | From | A tap |
|---|---|---|---|
| Time and weather | the time and date; now, the sky, the place, the day's high and low in °C | the PC, the time once: the touchpad counts on; the weather for the city you set | the next theme, kept: violet, teal, orange, dusk, aurora |
| CPU, RAM | how busy the PC is, how much of its memory is used, and both over the last two minutes | the PC, every three seconds | |
| Now playing | the song, its cover and how far it is, in the cover's colour | the PC | the cover or the names: the music screen; back, play, next, and on its side shuffle and repeat |
| Tiles | | | the shortcut pages, the music screen, the game pad, Settings; `More`: the TV remote, the jog dial, the keyboard, the control center |
| The strip | the PC's name, with a green dot while its companion is heard; where the input goes, or what is wrong with that link; the touchpad's own temperature; how long the PC has been on | the PC, itself | the next of three |
| ... its second | the PC's disk (yellow from 90%), its network's traffic; the touchpad's battery (`+`: plugged in) and time on | the PC, itself | |
| ... its third | the PC's volume, the theme's name; the touchpad's free memory, and how long its last whole page took to draw | the PC, itself | |

At the top, `USB` and `BLE` are lit while the touchpad or the dongle uses them.

Shuffle and repeat are dim where the player does not let them be changed from
outside (many do not), and without the companion: Windows has no key for
either, so the touchpad sends Ctrl+Alt+Shift+F23 and F24, and the companion
does the rest. They, and how much memory the PC has in all, need the companion
and the dongle from this version or later; before that the card says how much
is free.

What nobody has said is a dash, never a guess: Windows has no temperature to
give without administrator rights, so the one there is the touchpad's chip's,
a moment after the page opens.
A graph's scale fits what it shows; the number over it says how much. Once a
second the parts that read differently are drawn again, and nothing else.

A touch that lights the dimmed screen, or a hand that rests on it, presses
nothing here but the song's keys.

The landscape is made by `tools/gen_dash.py`, not a photograph: one picture
for each way up, in five palettes.

The PC's part needs the NEXUS companion on the PC the input goes to
([below](#with-the-nexus-dongle-optional)). For the weather, put
`{ "city": "London" }` in `%LOCALAPPDATA%\NEXUS\gemini.json` on the PC (add
the line if the file is there) and start the companion again. The PC asks
[Open-Meteo](https://open-meteo.com) for that city every half hour; without a
city it never asks.

### Settings

From the control center's Settings button; `< Back` returns, swipe up
closes. Every change applies at once and is kept in settings, so it
survives restarts and deep sleep.

| Row | Range |
|---|---|
| Pointer speed | 50-400 counts per 100 px (default `CONFIG_NEXUS_TRACKPAD_SPEED`, 200) |
| Scroll speed | 40-8 px of finger per notch, right is faster (default `CONFIG_NEXUS_TRACKPAD_SCROLL_PX`, 20) |
| Natural scrolling | on / off (off: two fingers and the strip scroll as a mouse wheel) |
| Tap to click | on / off (the strip's middle click too) |
| Left-handed | the scroll strip on the right edge |
| Palm guard | ignore touches that land on the bottom edge (above) |
| Smooth motion | evens out the chip's lumpy steps, ~4.5 ms later (off; see "Latency" below) |
| Dim screen after | 15 s, 30 s, 1 min, 5 min; off 30 s later, deep sleep at 10 min on battery |
| Orientation | Vertical (cable at the bottom), or on its side with the cable Left or Right: see "On its side" |

The Kconfig values are only the starting point now; acceleration, zoom and
long-press stay Kconfig settings.

Brightness is kept in settings, so it survives restarts and deep sleep. The
slider stops at 15%, so it can't black the screen out; even then the control
center still answers to touch, so pulling it down and sliding up works in
the dark.

The text is Aileron Regular (public domain), rendered at 11, 13, 17, 20, 22, 34
and 54 px into `src/font_aa.h` by `tools/gen_font.py` (needs Pillow); no graphics
library.

**Speed.** A whole page is put together a band of rows at a time in memory,
every shape on it, and each band is sent once: 153,600 pixels a page and never
one twice, so nothing flashes black first. The next band is worked out while
the one before is being sent. Turning between shortcut pages redraws the keys
and the words, not the black round them, and small changes redraw only
themselves. Sending a page takes ~0.08 s at 32 MHz (spi3, the nRF52840's fast
SPI), ~0.15 s in the dongle build, which runs the screen at 16 MHz to stay
quiet beside its radio; working it out can take longer. The dashboard's
`Drawn` and the probe log say how long the last one really took. All
drawing runs on its own low-priority thread: a redraw never delays a touch
report.

CI also builds `nexus_touchpad_dongle_fast`: the dongle build with the screen
at 32 MHz, to try. If the pointer stutters or the link drops with it, go back
to `nexus_touchpad_dongle`.

A lone finger belongs to the zone it lands in, so sliding off the strip into
the area keeps scrolling. Two fingers are always a two-finger gesture, even
if one landed on the strip or the corner. While the control center or the
shortcut pad is up no finger points. The zones and the drawing share one layout,
`src/layout.h`.

## With the NEXUS dongle (optional)

By default the touchpad is its own Bluetooth/USB device. With a NEXUS
dongle it can instead join the keyboard halves as a third peripheral: the
dongle sends its pointer, scroll, clicks and shortcut keys to the computer
over its own USB cable, so there is no Windows Bluetooth lag. Nothing here
changes the default build; skip this section if you don't have a dongle.

**The touchpad** runs a different firmware: `nexus_touchpad_dongle` from the
same release, instead of `nexus_touchpad` (`build.yaml`: shields
`nexus_touchpad nexus_touchpad_dongle`). ZMK fixes a board's role when it is
built, so switching between the two firmwares is a reflash. The dongle
firmware still works without its dongle, over a USB cable or its own
Bluetooth profiles (below), so it is the one to keep. In that firmware:

- The control center's first tile is **Dongle** (connected, not connected,
  or ready to pair) and Output says **NEXUS** while the dongle is the
  link. Hold the Dongle tile 1 s to forget the dongle and pair again (another
  dongle, or after a reset on either side). The top row shows `Dongle`.
- The shortcut pad's and jog dial's keys go to the dongle on "lanes": each
  modifier and key is an input key code (0x2b0 and up) carrying its HID
  usage, and the dongle presses that key (`src/ip_keys.c`). A key that
  opens an app is typed the same way, Win+R, the name and Enter. The
  dongle never needs to know the buttons, so editing them needs no dongle
  rebuild.
- Scrolling stays smooth: the touchpad sends 1/16 notches
  (`CONFIG_NEXUS_TRACKPAD_WHEEL_UNITS`, 16 here) and the dongle tells the
  host so.
- Battery, screen, sleep and every gesture work as on its own.
- **No dongle? Plug in a USB cable.** With no dongle connected, the
  touchpad is a USB mouse and keyboard of the computer it is plugged into
  (`src/usb_direct.c`, `CONFIG_NEXUS_TOUCHPAD_USB_DIRECT`): pointer,
  smooth scroll, zoom, clicks, shortcuts, the jog dial, and the game pad
  as arrows, X, Z, Enter and Esc. No pairing and no driver. The top row
  and Output say **USB** while it is.
- **No dongle, no cable? Bluetooth.** Five Bluetooth profiles, one computer
  (or TV) each: the touchpad pairs as a Bluetooth mouse and keyboard of its
  own (`src/ble_direct.c`, `CONFIG_NEXUS_TOUCHPAD_BLE_DIRECT`). Each
  profile is a Bluetooth identity (an address) of its own: a computer only
  sees its own profile advertise, so two never fight over the touchpad,
  and the dongle's pairing is never touched (ZMK's split code advertises
  only to the last bond on its identity). On the Output screen tap an
  empty profile: it says **Ready to pair**; on the computer, add a
  Bluetooth device and pick **NEXUS Touchpad**. Then **Connected**, and
  the top row says `BT1` to `BT5`. One profile is in use at a time; tap another to
  switch. Hold a profile's row 1 s to forget its computer (remove NEXUS
  Touchpad on that computer too). An empty profile is open to pairing for
  two minutes after it is chosen, then says **Tap to pair** (tap it again):
  open to anyone nearby, so not for long. While its computer isn't there
  it advertises for it ("Not connected"), every 100-150 ms as a ZMK
  keyboard does (at 1 s a paired computer or TV missed it after a
  restart), and the dongle has the touchpad;
  with the dongle gone too, the computer comes first. The Bluetooth
  editor's window (Edit from PC) goes first while it is open.
- **Tap the Output tile** for the **Output** screen
  (`docs/screens/output.png`): Dongle, USB and BT 1 to BT 5, each with its
  state, a check on the one chosen (kept across restarts). Dongle: the dongle comes first; on a cable beside a connected
  dongle (charging) nothing goes over USB, and USB only takes over while
  there is no dongle ("USB / No dongle"). USB: whenever the touchpad is
  plugged into a computer it is that computer's, even with the dongle on.
  The dongle's link stays up (the halves never notice) but the touchpad's
  events stop on their way to it (`src/ip_usb_gate.c`). Unplugged, it goes
  back to the dongle until it is plugged in again ("USB / Not plugged in").
  Bluetooth likewise, with its paired computer in place of the cable.
  Whenever a link stops being in charge it first lets go of anything held.

**The dongle** needs one shield and one setting:

1. This repo in its config's `west.yml`, as a module.
2. The shield **`nexus_touchpad_central`** added to the dongle's build in
   `build.yaml` (e.g. `central_dongle nexus_dongle nexus_touchpad_central`).
   It brings everything else: the third split slot, the input-split, the
   processor that presses the shortcut keys and the game pad's bindings
   (`dts/nexus_touchpad/dongle.dtsi`, from `tools/gen_deck_dtsi.py`), smooth
   scrolling with mouse keys and encoder scroll scaled x16 to stay as fast,
   and the halves' split links at 15 ms with an 8 s timeout (the touchpad
   keeps 7.5 ms). Take it out and the dongle
   is a two-half dongle again.
3. In the dongle's own `.conf`: `CONFIG_BT_MAX_CONN` and
   `CONFIG_BT_MAX_PAIRED` one higher (a config file loads after the shield).

Why 15 ms for the halves: three split links at ZMK's 7.5 ms, plus the
computer's link and scanning, overloaded the dongle's radio. The touchpad's
link kept timing out and the computer's Bluetooth link dropped every few
minutes. The NEXUS module now holds the halves to the configured timing
when they ask for tighter; the touchpad alone asks for, and keeps, 7.5 ms,
since a pointer's delay is felt and one fast link beside two slow ones is
far lighter than three fast ones. In dongle mode the touchpad sends movement
at most every 6 ms (`CONFIG_NEXUS_TRACKPAD_DONGLE_PACE_MS`), so every touch
report goes at once (the chip reports every ~13.4 ms), stays on the 1M radio
mode, transmits at +8 dBm and runs its display bus at 16 MHz on standard
drive, all to keep its radio link clean. It also never sleeps through the
dongle's connection events (latency 0) and listens over wider windows
(500 ppm sleep clock): before that, every link died exactly one timeout
after connecting, when the touchpad first dozed and woke off-time.

Latency: the pointer makes two trips, touchpad to dongle (7.5 ms) and
dongle to computer. With the dongle on USB the second trip is ~1 ms; on
Bluetooth it is another 7.5-15 ms, so plug the dongle in for the quickest
pointer. The touch chip itself reports ~75 times a second (its own scan
rate, whatever it is asked for): that is the most real updates there are.
Settings' Smooth motion evens out the chip's lumpy steps (2, 3, 7 px at a
steady hand): each report goes two thirds at once, a third with the next,
~4.5 ms later on average; it is off unless you turn it on.

**The song, and pages that follow the app.** With the NEXUS companion running
on a Windows PC (`tools/nexus-host/install.cmd` in the
[Nexus](https://github.com/vaibhav8600-rgb/Nexus) repo), whether the input
goes there through the dongle, by USB or by Bluetooth:

![The song at the top of the Media page, a long one cut short, and the time with no song](docs/screens/now_playing.png)

- The shortcut pages show the song and artist playing on the PC, top right;
  grey while paused.
- The shortcut pad, when open, turns to the page for the app you switch to:
  VS Code to Developer, Spotify to Media, a browser to Everyday. It turns
  once per switch, so you can swipe elsewhere; it never opens the pad, never
  leaves the jog dial, the game pad or the TV remote, and waits for your
  finger to lift. The taskbar, Start and File Explorer leave the page as
  it is.
- Which app has which page is `%LOCALAPPDATA%\NEXUS\pages.json` on the PC;
  `"follow": false` in it turns this off. Only the page's number leaves the
  PC, never the app's name.
- The [dashboard](#dashboard) shows the time, the PC's load, name, disk and
  network, the song and the weather.
- The [music screen](#music) shows the song's cover, its place and the PC's
  volume. The cover is made small on the PC and goes to the dongle and the
  touchpad, nowhere else. Its wave needs the companion, the dongle and the
  touchpad all from this version or later.
- Without the dongle the companion finds the touchpad itself
  (`src/host_lines.h`): by USB in HID reports, so the shortcut editor keeps the
  serial port; by Bluetooth in a service of its own. Only the computer the input
  goes to is listened to. A TV or a phone has no companion: there the
  touchpad shows the time and what it knows itself.

The dongle, the touchpad and the companion all need this version.

**Pairing**: ZMK numbers peripherals in the order they first pair, and the
NEXUS dashboard shows numbers 0 and 1 as the halves. With the halves already
paired, power the touchpad on near the dongle and it becomes number 2 by
itself. After a `settings_reset`, pair the halves first. Back to standalone:
flash `nexus_touchpad`, then `settings_reset` on the touchpad if it won't
pair with the computer.

Changed `src/gamepad.h`? Re-run `python tools/gen_deck_dtsi.py` and update
the dongle's `nexus-touchpad` revision too (CI fails if the two differ).
The touchpad and the dongle must both have the lanes (this version on): an
older dongle doesn't know them, and the shortcut keys do nothing.

## Power

- **Backlight**: at the control center's brightness (70% until set) while
  in use; dims to 10% (never above the brightness) after the Settings
  page's dim time (15 s until set), and goes off 30 s after that. The
  panel's controller goes to sleep with it (SLPIN, keeping the picture),
  and the touch chip drops to its slow monitor scan when nothing touches.
  Any touch brings both back; with the screen dark, that touch only wakes
  it (no click, no pointer movement), as on a phone.
- **Deep sleep**, on battery only: after 10 minutes without a touch the
  nRF52840 powers off (System OFF), the display is held in reset (its own
  sleep state), and the touch chip keeps scanning slowly. A touch wakes it:
  the touchpad restarts (about a second, then Bluetooth reconnects) and that
  touch only wakes it. Plugged into USB it never deep-sleeps.
- **Battery**: shown in the control center, and reported to the host over
  Bluetooth, like any ZMK keyboard.
- **USB**: its own product ID, 1D50:615F (ZMK's default 615E is the NEXUS
  dongle's too, and the NEXUS companion would open the touchpad's port).
- **Bluetooth**: works like any ZMK device: pair it as "NEXUS Touchpad",
  `BT1`-`BT5` profiles, USB preferred when plugged in.

**Measuring battery life.** `tools/battery_log.ps1` reads the battery level
the touchpad reports to Windows over Bluetooth every few minutes, logs it
to a CSV and prints the drain rate and the hours a full charge would last:

```powershell
powershell -ExecutionPolicy Bypass -File .\tools\battery_log.ps1
```

That is from the repo folder; from anywhere else, give the script's full
path. The CSV goes next
to the script (`tools/battery.csv`, ignored by git). Run it with USB
unplugged and use the touchpad as usual for a few hours (1% steps, read
from the voltage). The backlight is by far the biggest draw while the
screen is on, so brightness and the dim time matter most.

Starting values are Kconfig settings: `CONFIG_NEXUS_TOUCHPAD_BL_FULL`,
`_BL_DIM`, `_DIM_AFTER_S`, `_OFF_AFTER_S` (off comes OFF - DIM after
dimming), `_SLEEP_AFTER_S` (0 = never).

## Firmware layout

```
config/west.yml                      ZMK pinned to one commit
build.yaml                           what CI builds
config/boards/shields/nexus_touchpad shield: pins, touch and display nodes
src/trackpad.c                       FT6336U -> mouse events for ZMK
src/gestures.c                       gesture rules (tests/gestures_test.c)
src/ft6336_frame.h                   touch frame parsing (tested too)
src/ui.c, src/layout.h               screen, zones, backlight, deep sleep
src/prefs.h                          Settings page values the trackpad reads
src/font_aa.h                        fonts, from tools/gen_font.py
src/shortcuts.c, src/deck.h          the shortcut pad's starting keys
src/ui_edit.c                        the button editor on the glass (in ui.c)
src/editor_ble.c, src/ui_link.c      the editor over Bluetooth, and its screen
src/deck.c, src/deck_text.c          kept pages, the web editor's USB port
src/keys.c                           sends them (keys, or Win+R and a name)
src/ip_keys.c                        the dongle's side: presses the lanes
src/gamepad.h                        the game pad's buttons, held (keys.c sends them)
src/remote.h                         the TV remote's keys (keys.c sends them)
src/usb_direct.c                     dongle firmware: where input goes; its USB HID
src/ble_direct.c                     dongle firmware: five Bluetooth profiles (HID)
src/ip_usb_gate.c                    stops the touchpad's events to the dongle
src/host_info.h, src/host_info.c     from the PC: the song, the time, the weather, the app's page (tested)
src/host_lines.h                     the companion's lines, without the dongle (tested)
src/ui_music.c, src/music.h          the music screen (in ui.c), its keys (keys.c sends them)
src/ui_wave.c                        its wave and ring (in ui_music.c)
src/ui_dash.c                        the dashboard (in ui.c)
src/watch.c                          restarts a touchpad that crashed or stopped drawing
src/dash_aa.h                        its landscape and icons, from tools/gen_dash.py
src/dial.h                           the jog dial's keys and angle maths
src/icons.h, src/icons_aa.h          its icons, from tools/gen_icons.py
config/.../nexus_touchpad_dongle     the NEXUS dongle peripheral build (optional)
config/.../nexus_touchpad_fast       the same with the screen at 32 MHz, to try
dts/nexus_touchpad/dongle.dtsi       the dongle's side, from tools/gen_deck_dtsi.py
tools/render_screens.py              docs/screens/*.png, a copy of ui.c's drawing
                                     (tv_*, output, now_playing, music, dashboard:
                                     from ui.c itself)
tools/render_hero.py                 docs/hero/*/*.png, product shots from the case STL
tools/battery_log.ps1                battery drain over Bluetooth, to a CSV
tools/uf2_check.py                   CI: every .uf2 ends below 0xAC000
config/.../nexus_touchpad.keymap     pinch -> Ctrl input processor
dts/bindings, Kconfig, zephyr/       this repo as a Zephyr module
```

ZMK is pinned in `config/west.yml` and `.github/workflows/build.yml`. Bump
both together, on purpose.

## Hardware

### Parts

| Part | Qty | Notes |
| --- | --- | --- |
| Waveshare 3.5" capacitive touch LCD | 1 | SKU 29318: ST7796S display, FT6336U touch; with its 15-wire cable |
| nice!nano v2, or a compatible nRF52840 board | 1 | the same pins and size, USB-C |
| LiPo battery, 3.7 V, size 603048 | 1 | the one used is 48.4 x 29.8 x 7.4 mm; check + and - before connecting it |
| Slide switch, SS12D00 | 1 | power; body up to 10 mm long |
| Tactile button, 6x6x8 mm, 4 pins | 1 | reset |
| Screws, M2.5 x 12 mm | 4 | from below, into the display's standoffs; no longer, or they reach its board |
| 2-pin connector | 1 pair | optional: to unplug the battery |
| Thin silicone wire, foam tape | | wiring, and to hold the battery |
| Touchpad case v11.4 | 1 | printed |
| Sofle case with rails v11.4 | 1 or 2 | printed: one for each half it should sit on |
| Counterweight | 60-110 g a half | steel washers or lead sinkers, and glue; for a tented keyboard |
| PLA | 250-300 g | both Sofle cases and the touchpad's |

No magnets: only the earlier case had them. To use it on its own, without a
Sofle, the touchpad case is the only print. The NEXUS dongle is optional and
has [its own list](https://github.com/vaibhav8600-rgb/nexus/blob/main/docs/hardware.md#bill-of-materials).

### Files

- `hardware/case/`: case **v11.4, the one to print**: rails built into the
  Sofle cases, no magnets, no dock. `nexus_touchpad_case_v11_4` (STL and
  STEP) is the touchpad case, one for either half (turned 180°);
  `sofle_left_v11_4_rails.stl` / `sofle_right_v11_4_rails.stl` are the Sofle
  cases reprinted with two T-rails on the inner wall and a counterweight
  pocket in the floor. Gravity holds it, straight down on, straight up off.
  `README_v11_4.md` has the print settings (0.30 mm clearance, no test
  print), counterweight and assembly; `AUDIT_v11_4.md` the fit, strength and
  stability checks; `nexus_v11_4_parts.png` renders of every part.
  The touchpad's insides are built as in v7.4.1, without the magnets.

  Earlier, magnetic: case v7.4.1 (STL and STEP, with the
  generating script; `_reset6x6x8` is the variant for a 6x6x8 reset button
  pressed with a fingernail, the plain one takes a 6x6x6 behind a pin hole).
  21.3 mm tall, so the glass sits flush with the Sofle's rim; KP-603048
  battery (48.4 x 29.8 x 7.4 mm) with 4 mm above it; M2.5 x 12 screws from
  below; USB-C, a 10 mm slide switch and the reset at the USB end. Also the
  Sofle shells with magnet pockets and magnet test coupons.
  `README_v7_4_1.md` has the print notes and
  `nexus_touchpad_v7_4_assembly_steps.png` the eight assembly steps;
  `README_v7_2.md` the earlier notes that still hold (microSD recess, the
  audit against Waveshare's drawing).
- `hardware/display/`: Waveshare's 3D model and drawing for the display.
- `hardware/sofle/`: the original Sofle right shell the magnet pockets were
  cut into.

## License

MIT: firmware, case files and docs. See [LICENSE](LICENSE). Waveshare's
model and drawing in `hardware/display/` stay under Waveshare's own terms.
