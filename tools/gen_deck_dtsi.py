"""Write the NEXUS dongle's side of the touchpad: dts/nexus_touchpad/dongle.dtsi.

    python tools/gen_deck_dtsi.py           # write it
    python tools/gen_deck_dtsi.py --check   # CI: fail if it is out of date

It holds the dongle's input-split node for the touchpad and a listener that
turns its events into the dongle's HID. The shortcut pad's keys (and the jog
dial's) come as presses on lanes (NEXUS_LANE_CODE in src/deck.h), pressed by
the dongle as whatever key they carry (src/ip_keys.c): the buttons can change
on the touchpad without the dongle knowing them. The game pad's buttons
(src/gamepad.h) are bound to NEXUS actions, so they play the dongle's games,
and the pinch's INPUT_BTN_5 to Ctrl. Re-run after editing src/gamepad.h.
"""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
GAMEPAD_H = ROOT / "src" / "gamepad.h"
DECK_H = ROOT / "src" / "deck.h"
OUT = ROOT / "dts" / "nexus_touchpad" / "dongle.dtsi"

INPUT_BTN_5 = 0x105
PAD_CODE_BASE = 0x2F0  # src/gamepad.h
LANE_CODE = 0x2B0  # src/deck.h


def pad_buttons():
    """[(name, NEXUS action)] from src/gamepad.h's PAD_BUTTONS, in order."""
    text = GAMEPAD_H.read_text()
    assert f"#define PAD_CODE_BASE 0x{PAD_CODE_BASE:x}" in text, "PAD_CODE_BASE moved"
    return re.findall(r'^\s*F\((\w+), "[^"]*", (NEXUS_ACT_\w+), \w+\)', text, re.M)


def render():
    deck = DECK_H.read_text()
    assert f"#define NEXUS_LANE_CODE 0x{LANE_CODE:x}" in deck, "NEXUS_LANE_CODE moved"
    lanes = int(re.search(r"#define NEXUS_LANES (\d+)", deck)[1])
    assert LANE_CODE + lanes <= PAD_CODE_BASE, "lanes run into the game pad's codes"
    codes, binds, notes = [f"0x{INPUT_BTN_5:03x}"], ["<&kp LCTRL>"], ["pinch: Ctrl"]
    for b, (name, act) in enumerate(pad_buttons()):
        codes.append(f"0x{PAD_CODE_BASE + b:03x}")
        binds.append(f"<&nexus_action {act}>")
        notes.append(f"game pad: {name}")
    rows = "\n".join(f"            {c}  /* {n} */" for c, n in zip(codes, notes))
    brows = ",\n".join(f"            {b}" for b in binds)
    return f"""/*
 * The NEXUS dongle's side of the NEXUS Touchpad, from tools/gen_deck_dtsi.py:
 * don't edit, re-run the tool.
 *
 * The nexus_touchpad_central shield includes it: add that shield to the
 * dongle's build (the touchpad's repo is a Zephyr module in the dongle
 * config's west.yml). The touchpad runs the nexus_touchpad_dongle firmware;
 * reg below matches its input-split.
 *
 * Movement, scroll and buttons pass straight through the listener. Key
 * codes {LANE_CODE:#x}-{LANE_CODE + lanes - 1:#x} are lanes: the shortcut pad's and jog dial's
 * keys, pressed as whatever key each carries (nexus,input-processor-keys,
 * src/ip_keys.c).
 * Codes {PAD_CODE_BASE:#x} and up are the game pad's buttons, held as NEXUS actions
 * (the keyboard's game verbs): they play the dongle's games and never reach
 * the computer. INPUT_BTN_5 is the pinch (and the dial's zoom), held as Ctrl
 * so the wheel zooms.
 */
#include <dt-bindings/nexus.h>
#include <dt-bindings/zmk/keys.h>
#include <zephyr/dt-bindings/input/input-event-codes.h>

/ {{
    split_inputs {{
        #address-cells = <1>;
        #size-cells = <0>;

        nexus_touchpad_split: nexus_touchpad_split@0 {{
            compatible = "zmk,input-split";
            reg = <0>;
        }};
    }};

    nexus_touchpad_listener: nexus_touchpad_listener {{
        compatible = "zmk,input-listener";
        device = <&nexus_touchpad_split>;
        input-processors = <&nexus_touchpad_lanes>, <&nexus_touchpad_keys>;
    }};

    input_processors {{
        nexus_touchpad_lanes: nexus_touchpad_lanes {{
            compatible = "nexus,input-processor-keys";
            #input-processor-cells = <0>;
        }};

        nexus_touchpad_keys: nexus_touchpad_keys {{
            compatible = "zmk,input-processor-behaviors";
            #input-processor-cells = <0>;
            type = <INPUT_EV_KEY>;
            codes = <
{rows}
            >;
            bindings =
{brows};
        }};
    }};
}};
"""


def main():
    text = render()
    if "--check" in sys.argv:
        if not OUT.exists() or OUT.read_text() != text:
            sys.exit(f"{OUT.relative_to(ROOT)} is out of date: run python tools/gen_deck_dtsi.py")
        print("dongle.dtsi up to date")
        return
    OUT.parent.mkdir(parents=True, exist_ok=True)
    OUT.write_text(text, newline="\n")
    print(OUT)


if __name__ == "__main__":
    main()
