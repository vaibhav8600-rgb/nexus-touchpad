"""Draw the dashboard's two landscapes and its icons into src/dash_aa.h.

    python tools/gen_dash.py [preview.png]

Both landscapes are made here from noise (needs numpy): a violet dusk and an
aurora, one for each of the dashboard's themes. They are kept as 256 colours
of the display's own (RGB565), dithered, so the touchpad only copies them.
The icons are 4-bit alpha as the shortcut pad's, each at the size it is drawn.
"""
import sys
from pathlib import Path

import numpy as np
from PIL import Image

import gen_icons
from gen_icons import Pen

ROOT = Path(__file__).resolve().parent.parent
W, H = 300, 92
SS = 3  # oversampling


def noise(rng, n, size):
    """Smooth 1D noise, n points, a feature every `size` of them, -1 to 1."""
    k = rng.uniform(-1, 1, int(n / size) + 3)
    x = np.arange(n) / size
    i, f = x.astype(int), x % 1
    f = f * f * (3 - 2 * f)
    return k[i] * (1 - f) + k[i + 1] * f


def ridge(rng, base, peaks, rough):
    """The height of a range at each column, in rows from the top."""
    x = np.arange(W * SS) / SS
    y = np.full(W * SS, float(base))
    for cx, top, wide in peaks:
        y = np.minimum(y, top + np.abs(x - cx) * (base - top) / wide)
    for size, k in ((34, 1), (15, .55), (7, .32), (3, .17), (1.3, .08)):
        y += noise(rng, W * SS, size * SS) * rough * k
    return y * SS


def blend(img, rgb, a):
    a = np.clip(a, 0, 1)[..., None]
    return img * (1 - a) + np.array(rgb, float) * a


def rock(rng, img, top, lit, dark, haze, deep):
    """A range under `top`: gullies run down from the crest, the light comes
    from the left, and its foot is lost in the haze."""
    h, w = img.shape[:2]
    yy, xx = np.mgrid[0:h, 0:w]
    d = (yy - top[None, :]) / SS
    face = np.zeros((h, w))
    for size, k in ((13, 1), (6, .7), (2.6, .45)):
        n = noise(rng, 4 * w, size * SS)
        for side in (-1, 1):  # gullies lean away from the crest
            i = np.clip(xx + side * d * SS * .55 + w, 0, 4 * w - 2).astype(int)
            face += k * np.sign(n[i + 1] - n[i]) * np.abs(n[i]) ** .5
    slope = np.gradient(ndsmooth(top, 5 * SS))
    face = face * .28 - slope[None, :] * .55 + .1
    c = np.where((face > 0)[..., None], np.array(lit, float), np.array(dark, float))
    mid = (np.array(lit, float) + np.array(dark, float)) / 2
    c = mid + (c - mid) * np.clip(np.abs(face) * 1.7, 0, 1)[..., None]
    c = blend(c, haze, np.clip(d / deep, 0, 1) ** 1.3)
    a = np.clip(d * SS + .5, 0, 1)[..., None]
    return img * (1 - a) + c * a


def ndsmooth(v, n):
    return np.convolve(np.pad(v, n, mode="edge"), np.ones(2 * n + 1) / (2 * n + 1), "valid")


def trees(rng, img, base, colour):
    h, w = img.shape[:2]
    yy, xx = np.mgrid[0:h, 0:w]
    ground = (base + noise(rng, w, 40 * SS) * 2.5) * SS
    a = np.clip(yy - ground[None, :], 0, 1)
    x = 0.0
    while x < W:
        tall = rng.uniform(4, 11) * (.6 + .4 * abs(x / W - .5) * 2)
        foot = ground[min(int(x * SS), w - 1)] / SS + 1
        up = (foot - yy / SS) / tall
        half = (1 - up) * tall * .2 * (1 + .35 * np.sin(up * 34))
        a = np.maximum(a, np.clip((half - np.abs(xx / SS - x)) * SS, 0, 1) * (up > 0) * (up < 1))
        x += rng.uniform(1.6, 6)
    return blend(img, colour, a)


def sky(stops):
    y = np.linspace(0, 1, H * SS)
    at = [s[0] for s in stops]
    col = np.stack([np.interp(y, at, [s[1][k] for s in stops]) for k in range(3)], 1)
    return np.repeat(col[:, None, :], W * SS, 1)


def stars(rng, img, n, low):
    for _ in range(n):
        x, y = rng.integers(0, W * SS - 2), rng.integers(0, int(low * SS))
        a = rng.uniform(.25, .9) * (1 - y / SS / low) ** .5
        img[y:y + 2, x:x + 2] = img[y:y + 2, x:x + 2] * (1 - a) + 255 * a
    return img


def dusk():
    rng = np.random.default_rng(11)
    img = sky([(0, (16, 20, 62)), (.35, (44, 42, 112)), (.6, (118, 82, 160)),
               (.78, (226, 134, 158)), (1, (250, 186, 160))])
    img = stars(rng, img, 90, 48)
    img = rock(rng, img, ridge(rng, 72, [(24, 60, 60), (110, 62, 60), (290, 56, 70)], 3),
               (150, 112, 176), (104, 84, 156), (216, 134, 166), 22)
    img = rock(rng, img, ridge(rng, 84, [(206, 41, 74), (166, 60, 50), (250, 58, 50), (70, 68, 60)],
                               2.6),
               (236, 178, 200), (62, 56, 118), (120, 84, 150), 42)
    return trees(rng, img, 87, (14, 13, 40))


def aurora():
    rng = np.random.default_rng(5)
    img = sky([(0, (8, 24, 44)), (.5, (12, 52, 68)), (.8, (34, 104, 104)), (1, (70, 148, 134))])
    img = stars(rng, img, 110, 50)
    h, w = img.shape[:2]
    yy, xx = np.mgrid[0:h, 0:w]
    y, x = yy / SS, xx / SS
    curtains = ((50, .021, (70, 240, 170), .75, 40), (40, .033, (60, 210, 190), .5, 34),
                (34, .017, (150, 110, 230), .42, 30))
    for base, wave, col, k, tall in curtains:
        foot = base + 9 * np.sin(x * wave + base) - (x - 60) * .1
        rays = .62 + .38 * np.repeat(noise(rng, w, 4 * SS)[None, :], h, 0)
        up = (foot - y) / tall
        where = .35 + .65 * np.exp(-((x - 170 + base) / 95) ** 2)
        glow = np.where(up > 0, np.exp(-up * 2.3), np.exp(up * 11))
        img = blend(img, col, glow * rays * where * k)
    img = rock(rng, img, ridge(rng, 74, [(40, 60, 60), (120, 64, 50), (280, 55, 70)], 3),
               (58, 112, 120), (32, 76, 90), (60, 134, 128), 24)
    img = rock(rng, img, ridge(rng, 85, [(206, 42, 74), (160, 62, 50), (252, 58, 50), (64, 68, 60)],
                               2.6),
               (150, 196, 200), (18, 46, 60), (28, 78, 84), 44)
    return trees(rng, img, 87, (5, 18, 24))


def picture(img):
    """(palette as RGB565, a byte a pixel, how that looks)."""
    # Darker by a sixth: white words lie on it.
    im = Image.fromarray(np.clip(img * .84, 0, 255).astype("uint8")).resize((W, H), Image.BOX)
    pal = im.quantize(256, Image.MEDIANCUT, kmeans=3).getpalette()[:768]
    pal += [0] * (768 - len(pal))
    c565 = []
    for r, g, b in zip(pal[::3], pal[1::3], pal[2::3]):
        c565.append((r * 31 + 127) // 255 << 11 | (g * 63 + 127) // 255 << 5 |
                    (b * 31 + 127) // 255)
    shown = [v for c in c565 for v in
             ((c >> 11) * 255 // 31, (c >> 5 & 63) * 255 // 63, (c & 31) * 255 // 31)]
    p = Image.new("P", (1, 1))
    p.putpalette(shown)
    q = im.quantize(palette=p, dither=Image.FLOYDSTEINBERG)
    return c565, q.tobytes(), q.convert("RGB")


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


ICONS = [(chip, 26), (ram, 26), (laptop, 24), (usb, 22), (bluetooth, 22), (dongle, 22),
         (clock, 18), (disk, 18), (thermometer, 18), (network, 18), (ramfree, 18), (stopwatch, 18),
         (apps, 24), (note, 26), (controller, 28), (gen_icons.gear, 26), (gen_icons.bolt, 16),
         (note, 16), (pin, 12), (play, 16), (pause, 16), (prev, 18), (next_, 18)]


def icon(fn, n):
    p = Pen()
    fn(p)
    return p.img.resize((n, n), Image.BOX)


def rows(data, per=20):
    return ["    " + ", ".join(f"0x{b:02X}" for b in data[i:i + per]) + ","
            for i in range(0, len(data), per)]


def main():
    out = ["/* The dashboard's landscapes and icons, from tools/gen_dash.py: don't edit. */",
           "#pragma once", "", "#include <stdint.h>", "",
           f"#define HERO_W {W}", f"#define HERO_H {H}", "",
           "/* RGB565, high byte first, as the display takes it. */",
           "static const uint16_t hero_pal[2][256] = {"]
    pics = [picture(f()) for f in (dusk, aurora)]
    for pal, _, _ in pics:
        out.append("    {")
        swapped = [(c >> 8 | c << 8) & 0xFFFF for c in pal]
        out += ["        " + ", ".join(f"0x{c:04X}" for c in swapped[i:i + 12]) + ","
                for i in range(0, 256, 12)]
        out.append("    },")
    out += ["};", "", "static const uint8_t hero_px[2][HERO_W * HERO_H] = {"]
    for _, data, _ in pics:
        out += ["    {"] + ["    " + r for r in rows(data)] + ["    },"]
    out += ["};", ""]

    names, table, bits = [], [], bytearray()
    for fn, n in ICONS:
        name = f"DI_{fn.__name__.strip('_').upper()}"
        names.append(name if name not in names else f"{name}_S")
        table.append((n, len(bits)))
        px = icon(fn, n).load()
        for y in range(n):
            row = [(px[x, y] * 15 + 127) // 255 for x in range(n)] + [0]
            bits += bytes(row[x] << 4 | row[x + 1] for x in range(0, n, 2))
    out += ["enum dash_icon {"] + [f"    {n}," for n in names] + ["};", "",
            "/* 4-bit alpha, two pixels a byte, high nibble first. */",
            "static const struct {", "    uint8_t size;", "    uint16_t off;", "} dash_icons[] = {"]
    out += [f"    [{n}] = {{{s}, {o}}}," for n, (s, o) in zip(names, table)]
    out += ["};", "", "static const uint8_t dash_icon_bits[] = {"] + rows(bits) + ["};", ""]
    (ROOT / "src" / "dash_aa.h").write_text("\n".join(out), newline="\n")
    print(f"landscapes {2 * (W * H + 512)}, icons {len(bits)} bytes")

    if len(sys.argv) > 1:
        sheet = Image.new("RGB", (W * 3, H * 6 + 60), (30, 32, 50))
        for i, (_, _, im) in enumerate(pics):
            sheet.paste(im.resize((W * 3, H * 3), Image.NEAREST), (0, i * H * 3))
        x = 4
        for fn, n in ICONS:
            sheet.paste((255, 255, 255), (x, H * 6 + 14), icon(fn, n))
            x += n + 14
        sheet.save(sys.argv[1])


if __name__ == "__main__":
    main()
