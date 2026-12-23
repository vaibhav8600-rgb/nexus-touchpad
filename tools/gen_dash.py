"""Draw the dashboard's landscape and icons into src/dash_aa.h.

    python tools/gen_dash.py [preview.png]

One mountain, made here (needs numpy): ridges that fork on the way down, a
planet behind. It is lit twice, for the screen upright and on its side, and
kept as numbers into a palette, dithered; each of the dashboard's themes has
its palette, so it costs 544 bytes and no picture. The icons are 4-bit alpha
as the shortcut pad's, each at the size it is drawn.
"""
import sys
from pathlib import Path

import numpy as np
from PIL import Image

import gen_icons
from gen_icons import Pen

ROOT = Path(__file__).resolve().parent.parent

# --- the landscape ------------------------------------------------------------

W, H, SS = 320, 148, 3  # the scene, and how much finer it is worked out
GW, GD, Q = 320, 170, 3  # the ground: wide, deep, cells to a pixel
SEED = 4


def value(h, w, cells, seed):
    """Smooth noise, h x w, square cells, -1 to 1."""
    k = np.random.default_rng(seed).uniform(-1, 1, (int(cells * h / w) + 3, cells + 3))
    a, b = np.arange(h) * cells / w, np.arange(w) * cells / w
    i, j = a.astype(int), b.astype(int)
    f, g = a - i, b - j
    f, g = (f * f * (3 - 2 * f))[:, None], (g * g * (3 - 2 * g))[None]
    y, x = i[:, None], j[None]
    return (k[y, x] * (1 - f) * (1 - g) + k[y + 1, x] * f * (1 - g) +
            k[y, x + 1] * (1 - f) * g + k[y + 1, x + 1] * f * g)


class Ground:
    """Heights: every ridge is a run of cones, and what is highest stands."""

    def __init__(self, seed):
        self.rng = np.random.default_rng(seed)
        self.h = np.zeros((GD * Q, GW * Q), np.float32)
        self.z, self.x = np.mgrid[0:GD * Q, 0:GW * Q].astype(np.float32) / Q
        self.top = 0

    def crest(self, x, z, h, steep=1.12):
        r = h / steep
        a, b, c, d = [int(max(v, 0) * Q) for v in (z - r, z + r + 1, x - r, x + r + 1)]
        if h > .4:
            far = np.hypot(self.x[a:b, c:d] - x, self.z[a:b, c:d] - z)
            self.h[a:b, c:d] = np.maximum(self.h[a:b, c:d], h - steep * far)

    def ridge(self, x, z, h, way, drop, level):
        rng = self.rng
        side, left, lean = rng.choice((-1, 1)), rng.uniform(2, 5), rng.uniform(.7, 1.3)
        while h > 1:
            if rng.random() < .12:
                lean = rng.uniform(.25, 1.9)
            way += rng.normal(0, .10)
            x += np.cos(way) * .7
            z += np.sin(way) * .7
            h -= drop * lean * .7 * (1 + 1.1 * np.exp(-(self.top - h) / 9.))
            left -= .7
            self.crest(x, z, h)
            if left < 0 and level < 3:
                self.ridge(x, z, h - .3, way + side * rng.uniform(.65, 1.1),
                           drop * rng.uniform(1.15, 1.6), level + 1)
                side = -side
                left = rng.uniform(3, 8) * (1 + level * .4)

    def peak(self, x, z, h, drop, n, turn):
        self.top = h
        for k in range(n):
            self.ridge(x, z, h, turn + k * 2 * np.pi / n + self.rng.normal(0, .2),
                       drop * self.rng.uniform(.85, 1.15), 0)


def mountains():
    """(how lit, where the sky is) of every fine pixel: the ground seen from
    the valley, near to far, a column at a time."""
    g = Ground(SEED)
    for p in ((207, 74, 62, .50, 6, .35 + SEED * .13), (158, 96, 25, .42, 5, .1),
              (266, 92, 27, .42, 5, .6), (306, 104, 22, .42, 5, .2), (112, 108, 17, .38, 5, .3),
              (70, 112, 21, .38, 5, .1), (26, 108, 17, .38, 5, .9), (-4, 96, 22, .4, 5, .5)):
        g.peak(*p)
    hgt = g.h
    gh, gw = hgt.shape
    hgt += (value(gh, gw, 90, 1) + value(gh, gw, 200, 2) * .6) * np.clip(hgt / 18, 0, 1)
    a, b = np.gradient(hgt, 1 / Q)
    n = np.stack([-b, np.ones_like(b), a], -1)
    n /= np.linalg.norm(n, axis=-1, keepdims=True)
    sun = np.array([-.86, .44, .10])
    lit = np.clip((n * sun / np.linalg.norm(sun)).sum(-1), 0, 1)
    snow = np.clip((hgt - 15) / 20 + value(gh, gw, 55, 5) * .35, 0, 1)
    shade = lit ** 1.25 * (.20 + .95 * snow) + .030 + .035 * snow

    w, h = W * SS, H * SS
    val, top = np.zeros((h, w)), np.full(w, h)
    cols = (np.arange(w) / SS * Q).astype(int)
    for zi in range(gh - 1, -1, -1):
        y = np.clip((139 - hgt[zi, cols] - (1 - zi / gh) * 14) * SS, 0, h).astype(int)
        for x in np.nonzero(y < top)[0]:
            val[y[x]:top[x], x] = shade[zi, cols][x]
        top = np.minimum(top, y)
    return val, (np.arange(h)[:, None] < top[None, :]).astype(float)


def scene(val, sky, tint, cx, cy, r, glow_x, warm, at):
    """The mountains with the summit at column `at`, snow lit from the left, a
    pale sky low down and a dark planet about (cx, cy) behind."""
    h, w = val.shape
    src = np.clip(207 * SS + np.arange(w) - at * SS, 0, w - 1.001)
    i = src.astype(int)
    f = src - i
    val, sky = (a[:, i] * (1 - f) + a[:, i + 1] * f for a in (val, sky))
    val = (val + np.roll(val, 1, 1) + np.roll(val, -1, 1) + np.roll(val, 1, 0) +
           np.roll(val, -1, 0)) / 5
    sky = sky[..., None]
    t = np.array(tint, float)
    yy, xs = np.mgrid[0:h, 0:w] / SS
    glow = np.exp(-((yy - 116) / 22) ** 2) * np.exp(-((xs - glow_x) / 95) ** 2)
    s = (np.clip((yy - 28) / 92, 0, 1) ** 2 * 62 + glow * warm)[..., None] * t
    s += np.array((5, 5, 8))
    d = np.hypot(xs - cx, yy - cy)
    k = np.clip((cx + r * .35 - xs) / (r * 1.1), 0, 1) * np.clip((yy + 30) / 60, 0, 1)
    body = (9 + 30 * np.exp(-(r - d) / 26) * k)[..., None] * t
    edge = np.clip(r - d + .5, 0, 1)[..., None]
    s = s * (1 - edge * .8) + body * edge
    s += (np.exp(-np.abs(d - r) / .9) * k * 46)[..., None] * t
    v = np.clip(val, 0, 1.2) ** 1.12 * 1.25 + .010
    rock = (v * 205 + 5)[..., None] * (t * .35 + .65)
    haze = (np.clip((yy - 118) / 24, 0, 1) * .45)[..., None]
    rock = rock * (1 - haze) + t * 13 * haze
    img = np.clip(s * sky + rock * (1 - sky), 0, 255).astype("uint8")
    return np.asarray(Image.fromarray(img).resize((W, H), Image.BOX)).astype(float)


def rows565(pal):
    return [(int(r) * 31 + 127) // 255 << 11 | (int(g) * 63 + 127) // 255 << 5 |
            (int(b) * 31 + 127) // 255 for r, g, b in pal]


def picture(img, n):
    """(its n colours, a byte a pixel)."""
    im = Image.fromarray(img.clip(0, 255).astype("uint8"))
    p = im.quantize(n, Image.MEDIANCUT, kmeans=8)
    q = im.quantize(palette=p, dither=Image.FLOYDSTEINBERG)
    pal = (p.getpalette() + [0] * 768)[:n * 3]
    return np.array(pal, float).reshape(n, 3), np.asarray(q)


def by_light(stops):
    """Colours along `stops` for how light the picture is, no lighter than it."""
    at, col = [s[0] for s in stops], np.array([s[1] for s in stops], float)
    k = np.array((.299, .587, .114))

    def paint(pal, _):
        light = (pal * k).sum(1)
        c = np.stack([np.interp(light, at, col[:, i]) for i in range(3)], 1)
        return np.clip(c * (light / np.maximum((c * k).sum(1), 1))[:, None], 0, 255)
    return paint


def tinted(*t):
    """The light in another colour; upright only a breath of it."""
    def paint(pal, side):
        c = np.array(t if side else [1 + (v - 1) * .4 for v in t])
        light = (pal * (.299, .587, .114)).sum(1)[:, None]
        return np.clip(light * c / (c * (.299, .587, .114)).sum(), 0, 255)
    return paint


# In the order of ui_dash.c's dash_looks.
THEMES = [lambda pal, _: pal, tinted(.62, 1.02, 1.10), tinted(1.22, .94, .74),
          by_light([(0, (6, 6, 18)), (22, (44, 30, 96)), (60, (150, 78, 160)),
                    (110, (246, 128, 140)), (190, (255, 196, 160)), (255, (255, 244, 232))]),
          by_light([(0, (4, 10, 14)), (22, (12, 58, 70)), (60, (32, 150, 126)),
                    (110, (92, 226, 170)), (190, (190, 240, 214)), (255, (240, 255, 250))])]


def landscapes():
    """Upright 304 x 114 in 16 colours, on its side 256 x 140 in 256: there the
    sky is wide, and 16 showed their grain."""
    val, sky = mountains()
    up = scene(val, sky, (.93, .94, 1.06), 292, 118, 116, 150, 44, 211)[6:120, 7:311]
    side = scene(val, sky, (.72, .78, 1.22), 262, 150, 150, 130, 120, 203)[3:143, 33:289]
    h, w = side.shape[:2]
    y, x = np.arange(h), np.arange(w)  # no card round this one: its edges go
    fy = np.clip(y / 16, 0, 1) * np.clip((h - y) / 22, 0, 1)
    fx = np.clip((x + 2) / 14, 0, 1) * np.clip((w + 2 - x) / 14, 0, 1)
    return picture(up, 16), picture(side * (fy[:, None] * fx[None])[..., None], 256)


# --- icons, on gen_icons' 40 x 40 grid ----------------------------------------

def chip(p):
    for v in (13, 20, 27):
        for a, b in ((3, 8), (32, 37)):
            p.line((v, a), (v, b), w=2.6)
            p.line((a, v), (b, v), w=2.6)
    p.box(9, 9, 31, 31, r=3)
    p.box(15.5, 15.5, 24.5, 24.5, r=1.5, fill=True)


def ram(p):
    p.box(3, 9, 37, 28, r=2.5)
    for x in (9.5, 17.5, 25.5):
        p.box(x, 14, x + 5, 23, r=1, fill=True)
    for x in range(6, 36, 5):
        p.line((x, 30), (x, 33), w=2.4)


def laptop(p):
    p.box(8, 8, 32, 26, r=2.5)
    p.line((3, 32), (37, 32), w=3.4)


def usb(p):
    p.line((20, 6), (20, 34), w=2.8)
    p.poly((20, 1), (14.5, 9), (25.5, 9))
    p.dot(20, 35, 4)
    p.line((20, 28), (11, 22), (11, 16), w=2.8)
    p.line((20, 24), (29, 18), (29, 12), w=2.8)
    p.dot(11, 15, 3.2)
    p.box(26, 8.5, 32, 14.5, r=.5, fill=True)


def bluetooth(p):
    p.line((10, 12), (29, 28), (20, 36), (20, 4), (29, 12), (10, 28), w=3.2)


def dongle(p):
    p.box(13, 4, 27, 12, r=1, w=2.8)
    p.box(9, 13, 31, 36, r=4)
    p.dot(20, 24, 3)


def clock(p):
    p.ring(20, 20, 15, w=3.4)
    p.line((20, 11), (20, 21), (27, 24), w=3.2)


def disk(p):
    for y in (9, 20, 31):
        p.box(6, y - 4, 34, y + 4, r=3.6, fill=True)
        p.dot(28, y, 1.8, on=False)


def thermometer(p):
    p.box(15, 3, 25, 27, r=5, w=3)
    p.dot(20, 30, 8.5)
    p.line((20, 14), (20, 28), w=3.4)


def network(p):
    for x, s in ((12, 1), (28, -1)):
        a, b = 20 - 14 * s, 20 + 14 * s
        p.line((x, a), (x, b), w=3.6)
        p.line((x - 7, a + 7 * s), (x, a), (x + 7, a + 7 * s), w=3.6)


def ramfree(p):
    p.arc(20, 22, 15, 150, 390, w=3.6)
    p.line((20, 23), (28, 13), w=3.4)
    p.dot(20, 23, 3)


def stopwatch(p):
    p.ring(20, 23, 13, w=3.4)
    p.line((16, 4), (24, 4), w=3.4)
    p.line((20, 5), (20, 9), w=3)
    p.line((20, 23), (25, 16), w=3)


def apps(p):
    for y in (4, 15.5, 27):
        for x in (4, 15.5, 27):
            p.box(x, y, x + 9, y + 9, r=2.6, fill=True)


def controller(p):
    p.box(3, 11, 37, 28, r=8.4, fill=True)
    p.poly((5, 20), (3, 32), (7, 35), (14, 27))
    p.poly((35, 20), (37, 32), (33, 35), (26, 27))
    p.line((9, 19), (16, 19), w=2.6, on=False)
    p.line((12.5, 15.5), (12.5, 22.5), w=2.6, on=False)
    p.dot(25, 21, 2, on=False)
    p.dot(30, 17, 2, on=False)


def note(p):
    p.line((14, 31), (14, 9), (32, 5), (32, 27), w=3.4)
    p.poly((14, 9), (32, 5), (32, 12), (14, 16))
    p.dot(9.5, 31, 5.6)
    p.dot(27.5, 27, 5.6)


def pin(p):
    p.dot(20, 15, 12)
    p.poly((9.5, 21), (30.5, 21), (20, 38))
    p.dot(20, 15, 4.6, on=False)


def shuffle(p):
    p.line((4, 12), (11, 12), (25, 28), (34, 28), w=3)
    p.line((4, 28), (11, 28), (16, 22), w=3)
    p.line((20, 17.5), (25, 12), (34, 12), w=3)
    for y in (12, 28):
        p.line((29, y - 5), (35, y), (29, y + 5), w=3)


def repeat(p):
    p.line((6, 19), (6, 15), (9, 11), (33, 11), w=3)
    p.line((28, 5), (34, 11), (28, 17), w=3)
    p.line((34, 21), (34, 25), (31, 29), (7, 29), w=3)
    p.line((12, 23), (6, 29), (12, 35), w=3)


def more(p):
    for x in (11, 29):
        for y in (11, 29):
            p.ring(x, y, 6.4, w=3.2)


def eq(p):
    for x, h in ((5, 5), (12.5, 13), (20, 9), (27.5, 15), (35, 6)):
        p.line((x, 20 - h), (x, 20 + h), w=3.6)


def bars(p):
    for x, h in ((7, 8), (16, 18), (25, 28), (34, 13)):
        p.line((x, 34 - h), (x, 34), w=3.4)


def chevron(p):
    p.line((14, 6), (28, 20), (14, 34), w=3.6)


def tv(p):
    p.box(4, 8, 36, 29, r=3.5, w=3.2)
    p.line((14, 35), (26, 35), w=3.2)


def dial(p):
    p.ring(20, 20, 15, w=3.4)
    p.line((20, 7), (20, 14), w=3.4)
    p.dot(20, 20, 4)


def keyboard(p):
    p.box(3, 9, 37, 31, r=4, w=3)
    for y in (16, 22):
        for x in (10, 16.7, 23.3, 30):
            p.dot(x, y, 1.9)
    p.line((13, 27), (27, 27), w=2.6)


def sliders(p):
    for y, k in ((10, 27), (20, 13), (30, 24)):
        p.line((5, y), (35, y), w=2.8)
        p.dot(k, y, 6, on=False)
        p.ring(k, y, 3.6, w=2.8)


def speaker(p):
    p.poly((5, 15), (11, 15), (20, 7), (20, 33), (11, 25), (5, 25))
    p.arc(19, 20, 9, -45, 45, w=3)
    p.arc(19, 20, 16, -45, 45, w=3)


def palette(p):
    p.ring(20, 20, 15, w=3.4)
    for x, y in ((13, 17), (20, 12), (27, 17)):
        p.dot(x, y, 2.6)


def play(p):
    p.poly((11, 5), (11, 35), (35, 20))


def pause(p):
    p.box(9, 6, 16.5, 34, r=1.5, fill=True)
    p.box(23.5, 6, 31, 34, r=1.5, fill=True)


def prev(p):
    p.poly((34, 7), (34, 33), (13, 20))
    p.box(6, 7, 10.5, 33, r=1, fill=True)


def next_(p):
    p.poly((6, 7), (6, 33), (27, 20))
    p.box(29.5, 7, 34, 33, r=1, fill=True)


ICONS = [(chip, 27), (ram, 27), (laptop, 20), (usb, 18), (bluetooth, 18), (dongle, 18),
         (clock, 17), (disk, 18), (thermometer, 18), (network, 18), (ramfree, 18), (stopwatch, 18),
         (speaker, 18), (palette, 18), (apps, 21), (note, 24), (controller, 26),
         (gen_icons.gear, 23), (tv, 23), (dial, 23), (keyboard, 25), (sliders, 23), (more, 21),
         (chevron, 15), (gen_icons.bolt, 18), (pin, 12), (eq, 13), (bars, 13), (play, 16),
         (pause, 16), (prev, 15), (next_, 15), (shuffle, 19), (repeat, 19),
         (usb, 14), (bluetooth, 14), (play, 20), (pause, 20), (prev, 17), (next_, 17)]


def icon(fn, n):
    p = Pen()
    fn(p)
    return p.img.resize((n, n), Image.BOX)


def rows(data, per=20):
    return ["    " + ", ".join(f"0x{b:02X}" for b in data[i:i + per]) + ","
            for i in range(0, len(data), per)]


def main():
    (up_pal, up), (side_pal, side) = landscapes()
    pals = [np.concatenate([paint(up_pal, False), paint(side_pal, True)]) for paint in THEMES]
    nibbles = up[:, ::2] << 4 | up[:, 1::2]
    out = ["/* The dashboard's landscape and icons, from tools/gen_dash.py: don't edit. */",
           "#pragma once", "", "#include <stdint.h>", "",
           f"#define HERO_UP_W {up.shape[1]}", f"#define HERO_SIDE_W {side.shape[1]}",
           f"#define HERO_SIDE_H {side.shape[0]}", "",
           "/* RGB565, high byte first, as the display takes it: a theme's 16 colours",
           " * upright, then its 256 on the side. */",
           f"static const uint16_t hero_pal[{len(THEMES)}][16 + 256] = {{"]
    for pal in pals:
        out.append("    {")
        swapped = [(c >> 8 | c << 8) & 0xFFFF for c in rows565(pal)]
        out += ["        " + ", ".join(f"0x{c:04X}" for c in swapped[i:i + 12]) + ","
                for i in range(0, len(swapped), 12)]
        out.append("    },")
    out += ["};", "", "/* Two pixels a byte, high nibble first. */",
            "static const uint8_t hero_up[] = {"] + rows(nibbles.tobytes())
    out += ["};", "", "static const uint8_t hero_side[] = {"] + rows(side.tobytes()) + ["};", ""]

    names, table, bits = [], [], bytearray()
    for fn, n in ICONS:
        name = f"DI_{fn.__name__.strip('_').upper()}"
        names.append(name if name not in names else f"{name}_S")
        table.append((n, len(bits)))
        px = icon(fn, n).load()
        for y in range(n):
            row = [(px[x, y] * 15 + 127) // 255 for x in range(n)] + [0]
            bits += bytes(row[x] << 4 | row[x + 1] for x in range(0, n, 2))
    out += ["enum dash_icon {"] + [f"    {n}," for n in names]
    out += ["};", "", "/* 4-bit alpha, two pixels a byte, high nibble first. */"]
    out += ["static const struct {", "    uint8_t size;", "    uint16_t off;", "} dash_icons[] = {"]
    out += [f"    [{n}] = {{{s}, {o}}}," for n, (s, o) in zip(names, table)]
    out += ["};", "", "static const uint8_t dash_icon_bits[] = {"] + rows(bits) + ["};", ""]
    (ROOT / "src" / "dash_aa.h").write_text("\n".join(out), newline="\n")
    print(f"landscape {nibbles.size + side.size + 544 * len(THEMES)}, icons {len(bits)} bytes")

    if len(sys.argv) > 1:
        n = len(THEMES)
        sheet = Image.new("RGB", (2 * (304 + 256 + 30), n * 290 + 60), (0, 0, 0))
        for i, pal in enumerate(pals):
            for x, px, p in ((0, up, pal[:16]), (314, side, pal[16:])):
                im = Image.fromarray(p[px].astype("uint8"))
                sheet.paste(im.resize((im.width * 2, im.height * 2), Image.NEAREST),
                            (x * 2, i * 290))
        x = 4
        for fn, k in ICONS:
            sheet.paste((255, 255, 255), (x, n * 290 + 14), icon(fn, k))
            x += k + 8
        sheet.save(sys.argv[1])


if __name__ == "__main__":
    main()
