A small fix release: the touchpad no longer acts on touches nobody made.

## Which file

Double-tap reset, then copy one `.uf2` to the drive that opens.

| File | For |
|---|---|
| **`nexus_touchpad_dongle.uf2`** | **Most people.** Works with the NEXUS dongle, and without it by USB cable or Bluetooth. Has the dashboard, music screen and TV remote too. |
| `nexus_touchpad.uf2` | The plain standalone touchpad: gestures, shortcuts, jog dial and game pad, over Bluetooth or USB. |
| `nexus_touchpad_dongle_fast.uf2` | To try: the first file with a faster screen. If the pointer stutters, go back to the first. |
| `nexus_touchpad_probe.uf2` | The standalone one with a log over USB, for finding faults. |

## Fixed

- **The dashboard opened the music screen by itself.** The touch chip now and then reports a finger that is not there, for about 13 ms. Such a touch could also click or light a dark screen. It is ignored now.
- Tapping the song's timeline on the dashboard no longer opens the music screen. The cover, title and artist still do.

## Updating

- **From v0.2.0:** flash the touchpad only. The dongle and the keyboard halves need nothing, and your settings stay.
- **From v0.1.1:** read the [v0.2.0 notes](https://github.com/vaibhav8600-rgb/nexus-touchpad/releases/tag/v0.2.0) first. With the NEXUS dongle you have to update both.

## Good to know

- A very quick, light tap after a pause may be missed. The second one works.
