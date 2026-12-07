"""Draw the shortcut pad's icons into src/icons.h and src/icons_aa.h.

    python tools/gen_icons.py [preview.png]

Each icon is drawn here from lines, arcs and shapes on a 40 x 40 grid (no
icon font, nothing to license), 4x oversampled and averaged down to 4-bit
alpha like the fonts. The pad paints them white on a key's colour. To add
one: write a function below, add it to ICONS, re-run, use ICON_<NAME> in
src/shortcuts.c. With a path it also writes a sheet of them all.
"""
import math
import sys
from pathlib import Path

from PIL import Image, ImageDraw, ImageOps

SIZE = 40   # px, on the glass
S = 4       # oversampling
W = 3       # stroke, px
ROOT = Path(__file__).resolve().parent.parent


class Pen:
    """Draws in 40-unit coordinates: on = 255, off = 0 (cuts a gap)."""

    def __init__(self):
        self.img = Image.new("L", (SIZE * S, SIZE * S), 0)
        self.d = ImageDraw.Draw(self.img)

    @staticmethod
    def p(pts):
        return [(x * S, y * S) for x, y in pts]

    def line(self, *pts, w=W, on=True):
        c = 255 if on else 0
        self.d.line(self.p(pts), fill=c, width=round(w * S), joint="curve")
        for x, y in (pts[0], pts[-1]):  # round caps
            self.dot(x, y, w / 2, on)

    def dot(self, x, y, r, on=True):
        self.d.ellipse([(x - r) * S, (y - r) * S, (x + r) * S, (y + r) * S],
                       fill=255 if on else 0)

    def ring(self, x, y, r, w=W):
        self.dot(x, y, r + w / 2)
        self.dot(x, y, r - w / 2, False)

    def arc(self, x, y, r, a0, a1, w=W, on=True):
        """Degrees, clockwise from 3 o'clock, as Pillow."""
        n = max(8, int(abs(a1 - a0) / 6))
        pts = [(x + r * math.cos(math.radians(a0 + (a1 - a0) * i / n)),
                y + r * math.sin(math.radians(a0 + (a1 - a0) * i / n))) for i in range(n + 1)]
        self.line(*pts, w=w, on=on)

    def box(self, x0, y0, x1, y1, r=3, fill=False, on=True, w=W):
        c = 255 if on else 0
        if fill:
            self.d.rounded_rectangle([x0 * S, y0 * S, x1 * S, y1 * S], radius=r * S, fill=c)
        else:
            self.d.rounded_rectangle([(x0 - w / 2) * S, (y0 - w / 2) * S, (x1 + w / 2) * S,
                                      (y1 + w / 2) * S], radius=(r + w / 2) * S, fill=c)
            self.d.rounded_rectangle([(x0 + w / 2) * S, (y0 + w / 2) * S, (x1 - w / 2) * S,
                                      (y1 - w / 2) * S], radius=max(0, r - w / 2) * S, fill=0)

    def poly(self, *pts, on=True):
        self.d.polygon(self.p(pts), fill=255 if on else 0)

    def bezier(self, a, b, c, w=W):
        pts = [((1 - t) ** 2 * a[0] + 2 * (1 - t) * t * b[0] + t * t * c[0],
                (1 - t) ** 2 * a[1] + 2 * (1 - t) * t * b[1] + t * t * c[1])
               for t in (i / 16 for i in range(17))]
        self.line(*pts, w=w)


def speaker(p):
    p.poly((5, 15), (11, 15), (19, 8), (19, 32), (11, 25), (5, 25))


def clipboard(p):
    p.box(8, 7, 32, 36, 3)
    p.box(14, 3, 26, 10, 2, fill=True)


# --- the icons -------------------------------------------------------------


def copy(p):
    p.box(14, 5, 35, 26, 3)
    p.box(3, 12, 28, 37, 4, fill=True, on=False)
    p.box(6, 15, 26, 35, 3)


def paste(p):
    clipboard(p)
    p.line((20, 15), (20, 29))
    p.line((15, 24), (20, 29), (25, 24))


def clip_history(p):
    clipboard(p)
    for y in (17, 23, 29):
        p.line((14, y), (26, y), w=2.5)


def undo(p):
    p.arc(23, 23, 9, -90, 90)
    p.line((23, 14), (9, 14))
    p.line((23, 32), (14, 32))
    p.line((15, 8), (9, 14), (15, 20))


def redo(p):
    undo(p)
    p.img = ImageOps.mirror(p.img)
    p.d = ImageDraw.Draw(p.img)


def screenshot(p):
    for sx, sy in ((1, 1), (-1, 1), (1, -1), (-1, -1)):
        cx, cy = 20 - 15 * sx, 20 - 15 * sy
        p.line((cx, cy + 7 * sy), (cx, cy), (cx + 7 * sx, cy))
    p.ring(20, 20, 6)


def emoji(p):
    p.ring(20, 20, 15)
    p.dot(15, 16, 2.2)
    p.dot(25, 16, 2.2)
    p.arc(20, 21, 8, 25, 155, w=2.5)


def task_view(p):
    p.box(4, 9, 17, 31, 3)
    p.box(23, 9, 36, 31, 3)


def desktop(p):
    p.box(4, 7, 36, 28, 3)
    p.line((20, 29), (20, 33))
    p.line((13, 34), (27, 34))


def folder(p):
    p.line((5, 31), (5, 9), (15, 9), (18, 13), (35, 13), (35, 31), (5, 31))


def lock(p):
    p.arc(20, 17, 8, 180, 360)
    p.line((12, 17), (12, 19))
    p.line((28, 17), (28, 19))
    p.box(8, 18, 32, 35, 3, fill=True)
    p.dot(20, 25, 2.5, on=False)
    p.line((20, 26), (20, 30), w=2, on=False)


def mic_off(p):
    p.box(15, 4, 25, 24, 5)
    p.arc(20, 18, 10, 20, 160)
    p.line((20, 29), (20, 35))
    p.line((6, 6), (34, 34), w=7, on=False)
    p.line((7, 7), (33, 33))


def play_pause(p):
    p.poly((5, 10), (5, 30), (19, 20))
    p.box(23, 10, 27, 30, 1, fill=True)
    p.box(31, 10, 35, 30, 1, fill=True)


def prev_track(p):
    p.box(7, 10, 11, 30, 1, fill=True)
    p.poly((33, 10), (33, 30), (13, 20))


def next_track(p):
    prev_track(p)
    p.img = ImageOps.mirror(p.img)
    p.d = ImageDraw.Draw(p.img)


def vol_down(p):
    speaker(p)
    p.arc(20, 20, 7, -45, 45)


def vol_up(p):
    speaker(p)
    p.arc(20, 20, 7, -45, 45)
    p.arc(20, 20, 14, -45, 45)


def mute(p):
    speaker(p)
    p.line((25, 15), (35, 25))
    p.line((35, 15), (25, 25))


def stop(p):
    p.box(9, 9, 31, 31, 4, fill=True)


def music(p):
    p.d.ellipse([7 * S, 26 * S, 17 * S, 34 * S], fill=255)
    p.d.ellipse([23 * S, 22 * S, 33 * S, 30 * S], fill=255)
    p.line((16, 30), (16, 9), w=2.5)
    p.line((32, 26), (32, 5), w=2.5)
    p.poly((15, 8), (33, 4), (33, 10), (15, 14))


def video(p):
    p.box(3, 9, 37, 31, 8, fill=True)
    p.poly((16, 14), (16, 26), (26, 20), on=False)


def tv(p):
    p.box(4, 11, 36, 33, 3)
    p.line((13, 4), (20, 10), (27, 4))


def headphones(p):
    p.arc(20, 22, 14, 180, 360)
    p.box(4, 21, 11, 34, 3, fill=True)
    p.box(29, 21, 36, 34, 3, fill=True)


def sliders(p):
    for y, k in ((10, 26), (20, 13), (30, 22)):
        p.line((5, y), (35, y), w=2.5)
        p.dot(k, y, 6, on=False)
        p.ring(k, y, 3.5, w=2.5)


def globe(p):
    p.ring(20, 20, 15)
    p.d.ellipse([12 * S, 5 * S, 28 * S, 35 * S], outline=255, width=round(2.5 * S))
    p.line((6, 20), (34, 20), w=2.5)


def compass(p):
    p.ring(20, 20, 15)
    p.poly((28, 12), (22.5, 22.5), (12, 28), (17.5, 17.5))


def code(p):
    p.line((13, 11), (5, 20), (13, 29))
    p.line((27, 11), (35, 20), (27, 29))
    p.line((23, 8), (17, 32), w=2.5)


def terminal(p):
    p.box(4, 7, 36, 33, 3)
    p.line((10, 15), (15, 20), (10, 25), w=2.5)
    p.line((19, 26), (28, 26), w=2.5)


def notepad(p):
    p.box(8, 4, 32, 36, 3)
    for y in (13, 19, 25):
        p.line((14, y), (26, y), w=2.5)


def calculator(p):
    p.box(8, 4, 32, 36, 3)
    p.box(12, 8, 28, 14, 1, fill=True)
    for y in (20, 25.5, 31):
        for x in (14, 20, 26):
            p.dot(x, y, 2)


def mail(p):
    p.box(4, 9, 36, 31, 3)
    p.line((6, 12), (20, 22), (34, 12), w=2.5)


def hashtag(p):
    p.line((16, 6), (13, 34))
    p.line((27, 6), (24, 34))
    p.line((7, 14), (33, 14))
    p.line((6, 26), (32, 26))


def people(p):
    p.dot(27, 12, 5)
    p.d.pieslice([18 * S, 20 * S, 36 * S, 40 * S], 180, 360, fill=255)
    p.dot(14, 14, 7, on=False)
    p.d.pieslice([2 * S, 22 * S, 26 * S, 46 * S], 180, 360, fill=0)
    p.dot(14, 14, 5)
    p.d.pieslice([4 * S, 24 * S, 24 * S, 44 * S], 180, 360, fill=255)


def chat(p):
    p.ring(21, 19, 14)
    p.line((11, 29), (7, 36), (16, 32), w=2.5)


def activity(p):
    p.line((4, 20), (12, 20), (16, 9), (23, 31), (27, 20), (36, 20))


def gear(p):
    for k in range(8):
        a = math.radians(k * 45 + 22.5)
        p.line((20 + 10 * math.cos(a), 20 + 10 * math.sin(a)),
               (20 + 15 * math.cos(a), 20 + 15 * math.sin(a)), w=6)
    p.dot(20, 20, 12)
    p.dot(20, 20, 5, on=False)


def hammer(p):
    p.line((24, 15), (8, 32), w=4)
    p.line((18, 8), (31, 21), w=8)


def play(p):
    p.poly((11, 7), (11, 33), (33, 20))


def bug(p):
    for sy, y in ((-3, 20), (0, 26), (3, 32)):
        p.line((12, y), (5, y + sy), w=2.5)
        p.line((28, y), (35, y + sy), w=2.5)
    p.d.ellipse([11 * S, 13 * S, 29 * S, 36 * S], fill=255)
    p.dot(20, 10, 5)
    p.line((20, 17), (20, 33), w=1.5, on=False)


def search(p):
    p.ring(17, 17, 10)
    p.line((25, 25), (34, 34), w=4)


def comment(p):
    p.line((17, 7), (10, 33))
    p.line((30, 7), (23, 33))


def fmt(p):
    for y, x1 in ((9, 34), (16, 26), (23, 34), (30, 22)):
        p.line((6, y), (x1, y))


def branch(p):
    p.ring(12, 8, 4)
    p.ring(12, 32, 4)
    p.ring(28, 13, 4)
    p.line((12, 12), (12, 28))
    p.bezier((28, 17), (28, 26), (13, 27))


def bolt(p):
    p.poly((23, 3), (9, 22), (19, 22), (16, 37), (31, 16), (21, 16), (25, 3))


def file(p):
    p.line((9, 4), (23, 4), (31, 12), (31, 36), (9, 36), (9, 4))
    p.line((23, 4), (23, 12), (31, 12), w=2.5)


def pencil(p):
    p.line((12, 28), (29, 11), w=7)
    p.poly((5, 35), (8, 25), (15, 32))
    p.line((25, 10), (30, 15), w=1.5, on=False)


ICONS = [
    copy, paste, clip_history, undo, redo, screenshot, emoji, task_view, desktop, folder,
    lock, mic_off,
    play_pause, prev_track, next_track, vol_down, vol_up, mute, stop, music, video, tv,
    headphones, sliders,
    globe, compass, code, terminal, notepad, calculator, mail, hashtag, people, chat,
    activity, gear,
    hammer, play, bug, search, comment, fmt, branch, bolt, file, pencil,
]


def render(fn):
    """One icon, SIZE x SIZE, 8-bit alpha."""
    p = Pen()
    fn(p)
    return p.img.reduce(S)


def main():
    names = [f"ICON_{f.__name__.upper()}" for f in ICONS]
    head = ["/* Shortcut pad icons, from tools/gen_icons.py: don't edit. */",
            "#pragma once", "", f"#define ICON_SIZE {SIZE}", "", "enum icon {"]
    head += [f"    {n}," for n in names] + ["    ICON_COUNT,", "};", ""]
    (ROOT / "src" / "icons.h").write_text("\n".join(head), newline="\n")

    row_bytes = SIZE // 2
    lines = ["/* Shortcut pad icon bitmaps, from tools/gen_icons.py: don't edit.",
             f" * 4-bit alpha, {SIZE} x {SIZE}, two pixels a byte, high nibble first. */",
             "#pragma once", "", '#include "icons.h"', "",
             f"static const uint8_t icon_bits[ICON_COUNT][{SIZE * row_bytes}] = {{"]
    for fn, name in zip(ICONS, names):
        px = render(fn).load()
        out = bytearray()
        for y in range(SIZE):
            row = [(px[x, y] * 15 + 127) // 255 for x in range(SIZE)]
            out += bytes((row[x] << 4) | row[x + 1] for x in range(0, SIZE, 2))
        lines.append(f"    [{name}] = {{")
        for i in range(0, len(out), 20):
            lines.append("        " + ", ".join(f"0x{b:02X}" for b in out[i:i + 20]) + ",")
        lines.append("    },")
    lines += ["};", ""]
    (ROOT / "src" / "icons_aa.h").write_text("\n".join(lines), newline="\n")
    print(f"{len(ICONS)} icons")

    if len(sys.argv) > 1:
        cols = 12
        sheet = Image.new("L", (cols * 56, (len(ICONS) + cols - 1) // cols * 56), 40)
        for i, fn in enumerate(ICONS):
            sheet.paste(render(fn), (i % cols * 56 + 8, i // cols * 56 + 8))
        sheet.resize((sheet.width * 2, sheet.height * 2), Image.NEAREST).save(sys.argv[1])


if __name__ == "__main__":
    main()
