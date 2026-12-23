The touchpad is a small control panel now: a dashboard, a music screen, shortcut buttons you can edit, and a TV remote. It also works with or without the NEXUS dongle, from one firmware.

![The dashboard in its five themes, with sample data](https://raw.githubusercontent.com/vaibhav8600-rgb/nexus-touchpad/v0.2.0/docs/screens/dashboard.png)

## Which file

Double-tap reset, then copy one `.uf2` to the drive that opens.

| File | For |
|---|---|
| **`nexus_touchpad_dongle.uf2`** | **Most people.** Works with the NEXUS dongle, and without it by USB cable or Bluetooth. Has everything below. |
| `nexus_touchpad.uf2` | The plain standalone touchpad: gestures, shortcuts, jog dial and game pad, over Bluetooth or USB. |
| `nexus_touchpad_dongle_fast.uf2` | To try: the first file with a faster screen. If the pointer stutters, go back to the first. |
| `nexus_touchpad_probe.uf2` | The standalone one with a log over USB, for finding faults. |

## New

- **Dashboard**: time, weather, CPU, RAM, the song playing and the state of your links, in five themes. *
- **Music screen**: the cover, the place in the song, the volume, and a wave or ring that moves with the sound. *
- **Pages that follow the app** in front on your PC. *
- **Editable shortcuts**: hold a button to change it on the glass, or use [Anastasia UI](https://anastesia-ui.vercel.app) in Chrome or Edge, over USB or (with the dongle firmware) Bluetooth. Icons of your own, in colour.
- **With or without the dongle**: the dongle, a USB cable, or five Bluetooth profiles, chosen on the Output screen. Dongle firmware only.
- **TV remote** for Android TV, with a keyboard to type into it. Dongle firmware only.
- **Faster pages.**
- **Restarts itself** if the screen or touch ever stops. No setting is lost.

\* Dongle firmware only, and needs the NEXUS companion on a Windows PC (`tools/nexus-host/install.cmd` in [Nexus](https://github.com/vaibhav8600-rgb/Nexus)). Weather also needs [your city](https://github.com/vaibhav8600-rgb/nexus-touchpad/blob/v0.2.0/README.md#dashboard).

## Updating from v0.1.1

- **With the NEXUS dongle, update both.** Flash the touchpad, then rebuild and flash the dongle from this version of the module and the [Nexus](https://github.com/vaibhav8600-rgb/Nexus) module from 23 December 2026 (`da9546c`) or later. With an older dongle the shortcut buttons do nothing.
- The keyboard halves need nothing.
- Two-finger scrolling now goes the way a mouse wheel does. For the old direction, turn on Settings > Natural scrolling.
- If you use the companion, run its `install.cmd` again.
- Changing between the standalone and dongle firmware? Hold the Bluetooth or Dongle tile for 1 s afterwards, and pair again.

## Good to know

- With Bluetooth headphones the wave can run slightly ahead of the sound.
- Shuffle and repeat work only in players that let Windows change them.
- Touching the touchpad does not wake a sleeping PC.
