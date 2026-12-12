"""Write the NEXUS dongle's side of the touchpad: dts/nexus_touchpad/dongle.dtsi.

    python tools/gen_deck_dtsi.py           # write it
    python tools/gen_deck_dtsi.py --check   # CI: fail if it is out of date

As a dongle peripheral the touchpad can't type: each shortcut pad key goes
to the dongle as an input key code (DECK_CODE in src/deck.h), and this file
binds every code to the same key with ZMK's behaviors input processor. It
also holds the dongle's input-split node for the touchpad and the pinch's
INPUT_BTN_5 -> Ctrl. Keys that open an app by name (Win+R) are left out:
they are greyed out through the dongle. Re-run after editing src/shortcuts.c.
"""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SRC = ROOT / "src" / "shortcuts.c"
OUT = ROOT / "dts" / "nexus_touchpad" / "dongle.dtsi"

DECK_KEYS = 12
DECK_CODE_BASE = 0x2C0
INPUT_BTN_5 = 0x105


def pages():
    """[(name, [(label, key expression or None for a Run key)])]."""
    src = SRC.read_text()
    tables = {}
    for name, body in re.findall(r"static const struct shortcut (\w+)\[\] = \{(.*?)\n\};",
                                 src, re.S):
        keys = []
        for label, rest in re.findall(r'\{"([^"]*)", ICON_\w+, K_\w+, (.*)\},', body):
            keys.append((label, None if '"' in rest else rest.strip()))
        tables[name] = keys
    return [(n, tables[t]) for n, t in re.findall(r'PAGE\("([^"]*)", (\w+)\)', src)]


def render():
    codes, binds, notes = [f"0x{INPUT_BTN_5:03x}"], ["<&kp LCTRL>"], ["pinch: Ctrl"]
    for p, (page, keys) in enumerate(pages()):
        assert len(keys) <= DECK_KEYS, page
        for i, (label, key) in enumerate(keys):
            if key is None:
                continue
            codes.append(f"0x{DECK_CODE_BASE + p * DECK_KEYS + i:03x}")
            binds.append(f"<&kp {key}>")
            notes.append(f"{page}: {label}")
    rows = "\n".join(f"            {c}  /* {n} */" for c, n in zip(codes, notes))
    brows = ",\n".join(f"            {b}" for b in binds)
    return f"""/*
 * The NEXUS dongle's side of the NEXUS Touchpad, from tools/gen_deck_dtsi.py
 * (src/shortcuts.c): don't edit, re-run the tool.
 *
 * Include it in the dongle's overlay (the touchpad's repo is a Zephyr module
 * in the dongle config's west.yml), with
 *     #include <nexus_touchpad/dongle.dtsi>
 * and CONFIG_ZMK_SPLIT_BLE_CENTRAL_PERIPHERALS one higher. The touchpad runs
 * the nexus_touchpad_dongle firmware; reg below matches its input-split.
 *
 * Movement, scroll and buttons pass straight through the listener. Key codes
 * {DECK_CODE_BASE:#x} and up are the shortcut pad's keys (page * {DECK_KEYS} + key), bound
 * to the same keys as on the touchpad on its own; INPUT_BTN_5 is the pinch,
 * held as Ctrl so the wheel zooms.
 */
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
        input-processors = <&nexus_touchpad_keys>;
    }};

    input_processors {{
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
