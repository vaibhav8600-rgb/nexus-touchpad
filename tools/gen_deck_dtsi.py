"""Write the NEXUS dongle's side of the touchpad: dts/nexus_touchpad/dongle.dtsi.

    python tools/gen_deck_dtsi.py           # write it
    python tools/gen_deck_dtsi.py --check   # CI: fail if it is out of date

As a dongle peripheral the touchpad can't type: each shortcut pad key goes
to the dongle as an input key code (DECK_CODE in src/deck.h), and this file
binds every code to the same key with ZMK's behaviors input processor. Keys
that open an app by name get a macro the dongle types instead: Win+R, the
name, Enter, with the timings src/keys.c uses on its own. It also holds the
dongle's input-split node for the touchpad and the pinch's INPUT_BTN_5 ->
Ctrl. The game pad's buttons (src/gamepad.h) are bound to NEXUS actions, so
they play the dongle's games, and the jog dial's keys (src/dial.h) to their
keys. Re-run after editing src/shortcuts.c, src/gamepad.h, src/dial.h or
those timings.
"""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SRC = ROOT / "src" / "shortcuts.c"
KEYS_C = ROOT / "src" / "keys.c"
GAMEPAD_H = ROOT / "src" / "gamepad.h"
DIAL_H = ROOT / "src" / "dial.h"
OUT = ROOT / "dts" / "nexus_touchpad" / "dongle.dtsi"

DECK_KEYS = 12
DECK_CODE_BASE = 0x2C0
INPUT_BTN_5 = 0x105
PAD_CODE_BASE = 0x2F0  # src/gamepad.h: after 4 shortcut pages of 12
DIAL_CODE_BASE = 0x2A0  # src/dial.h: below the shortcut pages
QUEUE_SIZE = 128  # CONFIG_ZMK_BEHAVIORS_QUEUE_SIZE in nexus_touchpad_central.conf

# The key that types each character on a US layout: src/keys.c's char_key().
CHAR_KEY = {c: c.upper() for c in "abcdefghijklmnopqrstuvwxyz"}
CHAR_KEY.update({c: f"LS({c})" for c in "ABCDEFGHIJKLMNOPQRSTUVWXYZ"})
CHAR_KEY.update({str(d): f"N{d}" for d in range(10)})
CHAR_KEY.update({" ": "SPACE", ".": "DOT", "-": "MINUS", "_": "LS(MINUS)",
                 "/": "SLASH", "?": "LS(SLASH)", ":": "LS(SEMI)", "\\": "BSLH",
                 "=": "EQUAL", "&": "LS(N7)"})


def timing(name):
    """A #define from src/keys.c, in ms."""
    return int(re.search(rf"#define {name} (\d+)", KEYS_C.read_text())[1])


def pages():
    """[(name, [(label, ("key", ZMK key) or ("run", name to open))])]."""
    src = SRC.read_text()
    tables = {}
    for name, body in re.findall(r"static const struct shortcut (\w+)\[\] = \{(.*?)\n\};",
                                 src, re.S):
        keys = []
        for label, rest in re.findall(r'\{"([^"]*)", ICON_\w+, K_\w+, (.*)\},', body):
            run = re.search(r'"([^"]*)"', rest)
            if run:  # a C string: its \\ is one backslash
                keys.append((label, ("run", run[1].replace("\\\\", "\\"))))
            else:
                keys.append((label, ("key", rest.strip())))
        tables[name] = keys
    return [(n, tables[t]) for n, t in re.findall(r'PAGE\("([^"]*)", (\w+)\)', src)]


def pad_buttons():
    """[(name, NEXUS action)] from src/gamepad.h's PAD_BUTTONS, in order."""
    text = GAMEPAD_H.read_text()
    assert f"#define PAD_CODE_BASE 0x{PAD_CODE_BASE:x}" in text, "PAD_CODE_BASE moved"
    return re.findall(r'^\s*F\((\w+), "[^"]*", (NEXUS_ACT_\w+), \w+\)', text, re.M)


def dial_keys():
    """[(name, ZMK key)] from src/dial.h's DIAL_KEYS, in order."""
    text = DIAL_H.read_text()
    assert f"#define DIAL_CODE_BASE 0x{DIAL_CODE_BASE:x}" in text, "DIAL_CODE_BASE moved"
    keys = re.findall(r"^\s*F\((\w+), (.+?)\)\s*\\?$", text, re.M)
    assert DIAL_CODE_BASE + len(keys) <= DECK_CODE_BASE, "dial codes run into the deck's"
    return keys


def macro(node, label, name, hold, wait):
    """A ZMK macro that opens name with Win+R, as src/keys.c does."""
    bad = [c for c in name if c not in CHAR_KEY]
    assert not bad, f"{label}: can't type {bad} in {name!r}"
    # Win+R, the name and Enter: a press and a release each in ZMK's queue.
    assert 2 * (len(name) + 2) <= QUEUE_SIZE, f"{label}: {name!r} is too long"
    typed = " ".join(f"&kp {CHAR_KEY[c]}" for c in name)
    return f"""        /* {label}: {name} */
        {node}: {node} {{
            compatible = "zmk,behavior-macro";
            #binding-cells = <0>;
            tap-ms = <{hold}>;
            wait-ms = <{hold}>;
            bindings
                = <&macro_wait_time {wait}>, <&macro_tap &kp LG(R)>
                , <&macro_wait_time {hold}>, <&macro_tap {typed}>
                , <&macro_tap &kp RET>
                ;
        }};"""


def render():
    hold, wait = timing("HOLD_MS"), timing("RUN_OPEN_MS")
    codes, binds, notes = [f"0x{INPUT_BTN_5:03x}"], ["<&kp LCTRL>"], ["pinch: Ctrl"]
    macros = []
    for p, (page, keys) in enumerate(pages()):
        assert len(keys) <= DECK_KEYS, page
        for i, (label, (kind, what)) in enumerate(keys):
            code = DECK_CODE_BASE + p * DECK_KEYS + i
            codes.append(f"0x{code:03x}")
            notes.append(f"{page}: {label}")
            if kind == "run":
                node = f"tpm{code:x}"  # short: ZMK behavior names
                macros.append(macro(node, label, what, hold, wait))
                binds.append(f"<&{node}>")
            else:
                binds.append(f"<&kp {what}>")
    assert DECK_CODE_BASE + len(pages()) * DECK_KEYS <= PAD_CODE_BASE, "over 4 shortcut pages"
    for b, (name, act) in enumerate(pad_buttons()):
        codes.append(f"0x{PAD_CODE_BASE + b:03x}")
        binds.append(f"<&nexus_action {act}>")
        notes.append(f"game pad: {name}")
    for k, (name, key) in enumerate(dial_keys()):
        codes.append(f"0x{DIAL_CODE_BASE + k:03x}")
        binds.append(f"<&kp {key}>")
        notes.append(f"jog dial: {name}")
    mrows = "\n\n".join(macros)
    rows = "\n".join(f"            {c}  /* {n} */" for c, n in zip(codes, notes))
    brows = ",\n".join(f"            {b}" for b in binds)
    return f"""/*
 * The NEXUS dongle's side of the NEXUS Touchpad, from tools/gen_deck_dtsi.py
 * (src/shortcuts.c): don't edit, re-run the tool.
 *
 * The nexus_touchpad_central shield includes it: add that shield to the
 * dongle's build (the touchpad's repo is a Zephyr module in the dongle
 * config's west.yml). The touchpad runs the nexus_touchpad_dongle firmware;
 * reg below matches its input-split.
 *
 * Movement, scroll and buttons pass straight through the listener. Key codes
 * {DECK_CODE_BASE:#x} and up are the shortcut pad's keys (page * {DECK_KEYS} + key), bound
 * to the same keys as on the touchpad on its own; a key that opens an app is
 * a macro typing Win+R, its name and Enter (US layout). Codes {PAD_CODE_BASE:#x} and up are
 * the game pad's buttons, held as NEXUS actions (the keyboard's game verbs):
 * they play the dongle's games and never reach the computer. Codes {DIAL_CODE_BASE:#x} and
 * up are the jog dial's keys. INPUT_BTN_5 is the pinch (and the dial's zoom),
 * held as Ctrl so the wheel zooms.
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

    macros {{
{mrows}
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
