"""Render the touchpad's screens to PNGs, for the README.

    python tools/render_screens.py

A Python copy of src/ui.c's painting (same palette, fonts, geometry and
integer maths, from the same font renderer as tools/gen_font.py), so the
pictures match the glass to the pixel. Keep the two in step: a change to a
screen in ui.c wants the same change here, then a re-run. Writes
docs/screens/*.png and docs/screens/overview.png. The shortcut pad's pages
come straight from src/shortcuts.c and its icons from tools/gen_icons.py,
so they need no copying. Needs Pillow.
"""
import re
import sys
from math import isqrt
from pathlib import Path

from PIL import Image, ImageFont

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
import gen_font  # noqa: E402
import gen_icons  # noqa: E402

W, H = 320, 480
img = Image.new("RGB", (W, H))
PX = img.load()


def RGB(r, g, b):
    return ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)


C_BLACK = RGB(0, 0, 0)
C_PAD = RGB(24, 24, 26)
C_TILE = RGB(40, 40, 42)
C_FILL = RGB(58, 58, 60)
C_MARK = RGB(48, 48, 50)
C_GRAY3 = RGB(99, 99, 102)
C_GRAY = RGB(136, 136, 142)
C_BLUE = RGB(10, 132, 255)
C_GREEN = RGB(48, 209, 88)
C_RED = RGB(255, 69, 58)
C_WHITE = 0xFFFF


def to24(c):
    return ((c >> 11) << 3, ((c >> 5) & 63) << 2, (c & 31) << 3)


def paint(x, y, w, h, fn):
    for py in range(h):
        for px in range(w):
            if 0 <= x + px < W and 0 <= y + py < H:
                PX[x + px, y + py] = to24(fn(px, py))


def fill(x, y, w, h, c):
    paint(x, y, w, h, lambda px, py: c)


def mix(fg, bg, a):
    if a >= 16:
        return fg
    if a <= 0:
        return bg
    r = ((fg >> 11) * a + (bg >> 11) * (16 - a)) >> 4
    g = (((fg >> 5) & 63) * a + ((bg >> 5) & 63) * (16 - a)) >> 4
    b = ((fg & 31) * a + (bg & 31) * (16 - a)) >> 4
    return r << 11 | g << 5 | b


def clamp(v, lo, hi):
    return max(lo, min(hi, v))


def disc(px, py, cx16, cy16, r16):
    dx, dy = px * 16 + 8 - cx16, py * 16 + 8 - cy16
    return clamp(r16 + 8 - isqrt(dx * dx + dy * dy), 0, 16)


def rr_cover(px, py, w, h, r16):
    x, y = px * 16 + 8, py * 16 + 8
    dx = r16 - x if x < r16 else x - (w * 16 - r16) if x > w * 16 - r16 else 0
    dy = r16 - y if y < r16 else y - (h * 16 - r16) if y > h * 16 - r16 else 0
    if not dx or not dy:
        return 16
    return clamp(r16 + 8 - isqrt(dx * dx + dy * dy), 0, 16)


def rr(x, y, w, h, r16, on, off, bg, sx=None, sy=0, oy=0, rows=None):
    sx = w if sx is None else sx

    def fn(px, py):
        py += oy
        return mix(on if px < sx and py >= sy else off, bg, rr_cover(px, py, w, h, r16))
    paint(x, y + oy, w, rows if rows is not None else h, fn)


def rrect(x, y, w, h, r16, c, bg):
    rr(x, y, w, h, r16, c, c, bg)


FONTS = {}
for name, size, chars in gen_font.FONTS:
    f = ImageFont.load_default(size=size)
    asc, desc = f.getmetrics()
    FONTS[name] = (asc + desc, {c: gen_font.glyph(f, asc, c) for c in chars})


def glyph(f, c):
    g = FONTS[f][1].get(c)
    return g if g else (0, 0, 0, 0, 0, b"")


def text_w(f, s, track):
    return sum(glyph(f, c)[0] + (track if i < len(s) - 1 else 0) for i, c in enumerate(s))


def text_y(f, cy):
    adv, w, h, x, y, _ = glyph(f, "H")
    return cy - y - h // 2


def text(x, y, w, al, f, s, track, fg, bg):
    tw = text_w(f, s, track)
    x0 = 0 if al == "L" else (w - tw) // 2 if al == "C" else w - tw

    def fn(px, py):
        pen = x0
        for c in s:
            if pen > px + 4:
                break
            adv, gw, gh, gx0, gy0, bits = glyph(f, c)
            gx, gy = px - pen - gx0, py - gy0
            if 0 <= gx < gw and 0 <= gy < gh:
                b = bits[gy * ((gw + 1) // 2) + gx // 2]
                a = b & 15 if gx & 1 else b >> 4
                if a:
                    return mix(fg, bg, a + (a >> 3))
            pen += adv + track
        return bg
    paint(x, y, w, FONTS[f][0], fn)


# --- the screens, as in ui.c ---
ST_CY, BATT_X, PCT_X, PCT_W, CONN_X, CONN_W, PILL_W, PILL_H = 20, 281, 242, 35, 206, 33, 88, 24
UI_STRIP_W = 40
LEFT = False  # left-handed: the strip on the right
WARN = False  # the pill is the low-battery warning
UI_STRIP_X = 0
STRIP_W = 16
STRIP_X = UI_STRIP_X + (UI_STRIP_W - STRIP_W) // 2
STRIP_TOP, STRIP_BOTTOM = 52, H - 12
CC_M, CC_GAP = 20, 12
CC_COL = (W - 2 * CC_M - CC_GAP) // 2
CC_X1, CC_X2 = CC_M, CC_M + CC_COL + CC_GAP
CC_Y1, CC_H1 = 52, 134
CC_Y2 = CC_Y1 + CC_H1 + CC_GAP
CC_H2 = 210
CC_HS = (CC_H2 - CC_GAP) // 2
CC_Y3 = CC_Y2 + CC_HS + CC_GAP
CC_R16, CC_IN, SUN = 320, 14, 31
SUN_Y = CC_H2 - 46

pct, conn, up, plugged, level, mode = 87, "BT1", True, False, 70, None


def battery_icon(x, y, bg):
    c = C_RED if pct <= 20 else C_GREEN if plugged else C_WHITE
    rrect(x, y, 23, 12, 56, C_GRAY, bg)
    rrect(x + 1, y + 1, 21, 10, 40, bg, C_GRAY)
    rr(x + 2, y + 2, 19, 8, 24, c, bg, bg, sx=max(1, pct * 19 // 100))
    fill(x + 23, y + 4, 2, 4, C_GRAY)


def wordmark(bg):
    text(16, text_y("font_m", ST_CY), text_w("font_m", "NEXUS", 2), "L", "font_m", "NEXUS", 2,
         C_WHITE, bg)


def status(bg):
    text(CONN_X, text_y("font_s", ST_CY), CONN_W, "R", "font_s", conn, 0,
         C_WHITE if up else C_GRAY, bg)
    text(PCT_X, text_y("font_s", ST_CY), PCT_W, "R", "font_s", f"{pct}%", 0, C_WHITE, bg)
    battery_icon(BATT_X, ST_CY - 6, bg)


def pill(label):
    w = PILL_W
    x, y = W // 2 - w // 2, ST_CY - PILL_H // 2
    rrect(x, y, w, PILL_H, PILL_H * 8, C_BLACK, C_PAD)
    if label:
        tw = text_w("font_s", label, 0)
        text(W // 2 - tw // 2, text_y("font_s", ST_CY), tw, "L", "font_s", label, 0, C_WHITE,
             C_BLACK)


def chevron(cx, tip, size, upward, c):
    for i in range(size):
        fill(cx - i, tip + i if upward else tip - i, 2 * i + 1, 1, c)


def text_ink(f, s, track, x0, y0, x, y):
    py = y - y0
    if py < 0 or py >= FONTS[f][0] or x < x0 - 4:
        return 0
    pen = x0
    for c in s:
        if pen > x + 4:
            break
        adv, gw, gh, gx0, gy0, bits = glyph(f, c)
        gx, gy = x - pen - gx0, py - gy0
        if 0 <= gx < gw and 0 <= gy < gh:
            b = bits[gy * ((gw + 1) // 2) + gx // 2]
            v = b & 15 if gx & 1 else b >> 4
            if v:
                return v
        pen += adv + track
    return 0


def fade(pct, cut, size):
    return pct * size * cut // 10000


GLOWS = []
for (gx, gy, rx, ry, cut, r, g, b, al) in [
        (35, 45, 80, 60, 75, 92, 255, 192, 18),
        (6, 94, 65, 45, 72, 0, 224, 255, 51),
        (88, 10, 55, 40, 72, 214, 51, 255, 77)]:
    ex, ey = fade(rx, cut, W), fade(ry, cut, H)
    GLOWS.append((gx * W // 100, gy * H // 100, ex, ey, (256 << 16) // (ex * ex),
                  (256 << 16) // (ey * ey), r, g, b, al))
FALLOFF = [255 - isqrt(i * 254) for i in range(256)]
BAYER = [[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]]


def over(c, r, g, b, a):
    c[0] += int((r - c[0]) * a / 256)
    c[1] += int((g - c[1]) * a / 256)
    c[2] += int((b - c[2]) * a / 256)


def home():
    PILL_X, PILL_Y = W // 2 - PILL_W // 2, ST_CY - PILL_H // 2
    GRAB_X = W - 16 - 36
    cx0 = (W - UI_STRIP_W) // 2 if LEFT else (UI_STRIP_W + W) // 2
    wm_x = cx0 - text_w("font_l", "VAIBHAV", 6) // 2
    tech_x = cx0 - text_w("font_s", "TECH", 9) // 2
    pill_x = W // 2 - text_w("font_s", mode, 0) // 2 if mode else 0
    scx, scy = STRIP_X + STRIP_W // 2, (STRIP_TOP + STRIP_BOTTOM) // 2
    ebx = 5 if LEFT else W - 5 - 4  # the shortcut pad's edge bar

    def mark(x, y):
        up, down = y - (STRIP_TOP + 10), STRIP_BOTTOM - 10 - y
        if (0 <= up < 4 and abs(x - scx) <= up) or (0 <= down < 4 and abs(x - scx) <= down):
            return True
        return any(scy + i * 6 - 1 <= y < scy + i * 6 + 1 and scx - 4 <= x < scx + 4
                   for i in (-1, 0, 1))

    for y in range(H):
        for x in range(W):
            c = [11 - 6 * y // (H - 1), 0, 30 - 18 * y // (H - 1)]
            c[1] = c[0]
            for (gcx, gcy, ex, ey, kx, ky, r, g, b, al) in GLOWS:
                dx, dy = x - gcx, y - gcy
                if abs(dx) >= ex or abs(dy) >= ey:
                    continue
                u = (dx * dx * kx + dy * dy * ky) >> 16
                if u < 256:
                    over(c, r, g, b, al * FALLOFF[u] // 255)
            if STRIP_X <= x < STRIP_X + STRIP_W and STRIP_TOP <= y < STRIP_BOTTOM:
                a = rr_cover(x - STRIP_X, y - STRIP_TOP, STRIP_W, STRIP_BOTTOM - STRIP_TOP,
                             STRIP_W * 8)
                over(c, 191, 212, 255, a * 36 // 16)
                if mark(x, y):
                    over(c, 255, 255, 255, 150)
            if GRAB_X <= x < GRAB_X + 36 and 8 <= y < 12:
                over(c, 255, 255, 255, rr_cover(x - GRAB_X, y - 8, 36, 4, 32) * 110 // 16)
            if ebx <= x < ebx + 4 and EBAR_Y <= y < EBAR_Y + EBAR_H:
                over(c, 255, 255, 255, rr_cover(x - ebx, y - EBAR_Y, 4, EBAR_H, 32) * 110 // 16)
            if mode and PILL_X <= x < PILL_X + PILL_W and PILL_Y <= y < PILL_Y + PILL_H:
                a = rr_cover(x - PILL_X, y - PILL_Y, PILL_W, PILL_H, PILL_H * 8) * 220 // 16
                over(c, *((255, 69, 58) if WARN else (16, 16, 32)), a)
                a = text_ink("font_s", mode, 0, pill_x, text_y("font_s", ST_CY), x, y)
                over(c, 255, 255, 255, a * 235 // 15)
            a = (text_ink("font_l", "VAIBHAV", 6, wm_x, text_y("font_l", H // 2), x, y)
                 + text_ink("font_s", "TECH", 9, tech_x, text_y("font_s", H // 2 + 30), x, y))
            over(c, 255, 255, 255, a * 30 // 15)
            d = BAYER[y & 3][x & 3]
            v = (min(255, c[0] + (d >> 1)) >> 3 << 11 | min(255, c[1] + (d >> 2)) >> 2 << 5
                 | min(255, c[2] + (d >> 1)) >> 3)
            PX[x, y] = to24(v)


def tile(x, y, h):
    rrect(x, y, CC_COL, h, CC_R16, C_TILE, C_BLACK)


def labels(x, cy, title, sub):
    text(x + CC_IN, text_y("font_m", cy), CC_COL - 2 * CC_IN, "L", "font_m", title, 0, C_WHITE,
         C_TILE)
    text(x + CC_IN, text_y("font_s", cy + 21), CC_COL - 2 * CC_IN, "L", "font_s", sub, 0, C_GRAY,
         C_TILE)


def badge(x, y, d, c, f, s):
    tw = text_w(f, s, 0)
    rrect(x, y, d, d, d * 8, c, C_TILE)
    text(x + (d - tw) // 2, text_y(f, y + d // 2), tw, "L", f, s, 0, C_WHITE, c)


def panel():
    fill(0, 0, W, H, C_BLACK)
    wordmark(C_BLACK)
    status(C_BLACK)
    tile(CC_X1, CC_Y1, CC_H1)
    badge(CC_X1 + CC_IN, CC_Y1 + CC_IN, 44, C_BLUE if up else C_FILL, "font_m", "1")
    labels(CC_X1, CC_Y1 + 90, "Bluetooth", "Connected")
    tile(CC_X2, CC_Y1, CC_H1)
    bw = CC_COL - 2 * CC_IN
    text(CC_X2 + CC_IN, text_y("font_l", CC_Y1 + 34), bw, "L", "font_l", f"{pct}%", 0, C_WHITE,
         C_TILE)
    rr(CC_X2 + CC_IN, CC_Y1 + 62, bw, 8, 64, C_WHITE, C_FILL, C_TILE, sx=pct * bw // 100)
    labels(CC_X2, CC_Y1 + 90, "Battery", "On battery")
    tile(CC_X2, CC_Y2, CC_HS)
    badge(CC_X2 + CC_IN, CC_Y2 + 12, 36, C_BLUE, "font_s", "BT")
    labels(CC_X2, CC_Y2 + 64, "Bluetooth", "Output")
    split = CC_H2 - level * CC_H2 // 100
    rr(CC_X1, CC_Y2, CC_COL, CC_H2, CC_R16, C_WHITE, C_FILL, C_BLACK, sy=split)

    def sun(px, py):
        dx, dy = px - SUN // 2, py - SUN // 2
        d2 = dx * dx + dy * dy
        a = disc(px, py, SUN * 8, SUN * 8, 80)
        if 56 <= d2 <= 132 and (abs(dx) <= 1 or abs(dy) <= 1 or abs(dx - dy) <= 1
                                or abs(dx + dy) <= 1):
            a = 16
        return mix(C_GRAY, C_WHITE if py >= split - SUN_Y else C_FILL, a)
    paint(CC_X1 + (CC_COL - SUN) // 2, CC_Y2 + SUN_Y, SUN, SUN, sun)
    tile(CC_X2, CC_Y3, CC_HS)

    def moon(px, py):
        a = disc(px, py, 288, 288, 144) * (16 - disc(px, py, 368, 208, 128)) // 16
        return mix(mix(C_WHITE, C_FILL, a), C_TILE, disc(px, py, 288, 288, 288))
    paint(CC_X2 + CC_IN, CC_Y3 + 12, 36, 36, moon)
    labels(CC_X2, CC_Y3 + 64, "Screen off", "Touch to wake")
    for x, t in ((CC_X1, "Shortcuts"), (CC_X2, "Settings")):
        rrect(x, 414, CC_COL, 34, 160, C_TILE, C_BLACK)
        text(x + CC_IN, text_y("font_m", 431), 100, "L", "font_m", t, 0, C_WHITE, C_TILE)
        text(x + CC_COL - CC_IN - 12, text_y("font_m", 431), 12, "R", "font_m", ">", 0, C_GRAY,
             C_TILE)
    rrect(W // 2 - 60, 458, 120, 5, 40, C_GRAY, C_BLACK)


# --- shortcut pad, read from src/shortcuts.c and src/deck.h ----------------

DK_KEY, DK_GAP, DK_Y, DK_R16, DK_ICON_Y, DK_LABEL_CY = 88, 12, 52, 18 * 16, 14, 70
DK_X = (W - 3 * DK_KEY - 2 * DK_GAP) // 2
EBAR_Y, EBAR_H = 40 + 16, 44


def deck_pages():
    """[(name, [(label, icon index, colour)])], as shortcuts.c lists them."""
    deck_h = (ROOT / "src" / "deck.h").read_text()
    colours = {m[0]: RGB(int(m[1]), int(m[2]), int(m[3])) for m in re.findall(
        r"#define (K_\w+) DECK_RGB\((\d+), (\d+), (\d+)\)", deck_h)}
    icons = {f"ICON_{f.__name__.upper()}": i for i, f in enumerate(gen_icons.ICONS)}
    src = (ROOT / "src" / "shortcuts.c").read_text()
    tables = {}
    for name, body in re.findall(r"static const struct shortcut (\w+)\[\] = \{(.*?)\n\};",
                                 src, re.S):
        tables[name] = [(m[0], icons[m[1]], colours[m[2]]) for m in re.findall(
            r'\{"([^"]*)", (ICON_\w+), (K_\w+),', body)]
    return [(m[0], tables[m[1]]) for m in re.findall(r'PAGE\("([^"]*)", (\w+)\)', src)]


ICON_BITS = [gen_icons.render(f).load() for f in gen_icons.ICONS]


def deck(n):
    pages = deck_pages()
    name, keys = pages[n]
    fill(0, 0, W, H, C_BLACK)
    text(20, text_y("font_m", 22), 200, "L", "font_m", name, 0, C_WHITE, C_BLACK)
    rrect(W - 16 - 36, 8, 36, 4, 32, C_GRAY, C_BLACK)
    rrect(5, EBAR_Y, 4, EBAR_H, 32, C_GRAY, C_BLACK)
    for i, (label, icon, colour) in enumerate(keys):
        x = DK_X + i % 3 * (DK_KEY + DK_GAP)
        y = DK_Y + i // 3 * (DK_KEY + DK_GAP)
        lx = (DK_KEY - text_w("font_s", label, 0)) // 2
        ly = text_y("font_s", DK_LABEL_CY)
        ip = ICON_BITS[icon]

        def fn(px, py, label=label, colour=colour, lx=lx, ly=ly, ip=ip):
            ix, iy = px - (DK_KEY - gen_icons.SIZE) // 2, py - DK_ICON_Y
            if 0 <= ix < gen_icons.SIZE and 0 <= iy < gen_icons.SIZE:
                a = (ip[ix, iy] * 15 + 127) // 255
            else:
                a = text_ink("font_s", label, 0, lx, ly, px, py)
            c = mix(C_WHITE, colour, a + (a >> 3))
            return mix(c, C_BLACK, rr_cover(px, py, DK_KEY, DK_KEY, DK_R16))
        paint(x, y, DK_KEY, DK_KEY, fn)
    dots = len(pages) + 1
    x0 = W // 2 - (dots - 1) * 7 - 4
    for i in range(dots):
        rrect(x0 + i * 14, 454, 8, 8, 64, C_WHITE if i == n + 1 else C_GRAY3, C_BLACK)


SP_X, SP_IN, SROW_H, G1_Y = 20, 16, 56, 56
SP_W = W - 2 * SP_X
G1_H = 2 * SROW_H
SWROW_H = 48
G2_Y = G1_Y + G1_H + 14
G2_H = 3 * SWROW_H
G3_Y = G2_Y + G2_H + 14
G3_H = 80
HS_W, HS_H, KNOB = SP_W - 2 * SP_IN, 26, 11
SW_W, SW_H = 51, 31
SEG_X, SEG_Y, SEG_W, SEG_H = SP_X + SP_IN, G3_Y + 40, SP_W - 2 * SP_IN, 28


def settings():
    fill(0, 0, W, H, C_BLACK)
    tw = text_w("font_m", "Settings", 0)
    text(12, text_y("font_m", 22), 70, "L", "font_m", "< Back", 0, C_BLUE, C_BLACK)
    text((W - tw) // 2, text_y("font_m", 22), tw, "L", "font_m", "Settings", 0, C_WHITE, C_BLACK)

    def label(y, cy, t):
        text(SP_X + SP_IN, text_y("font_m", y + cy), 180, "L", "font_m", t, 0, C_WHITE, C_TILE)

    def hslider(r, v):
        vx = KNOB + v * (HS_W - 2 * KNOB) // 1000
        ty = HS_H // 2 - 2

        def fn(px, py):
            c = C_TILE
            if KNOB - 2 <= px < HS_W - KNOB + 2 and ty <= py < ty + 4:
                c = mix(C_BLUE if px < vx else C_FILL, C_TILE,
                        rr_cover(px - (KNOB - 2), py - ty, HS_W - 2 * KNOB + 4, 4, 32))
            return mix(C_WHITE, c, disc(px, py, vx * 16 + 8, HS_H * 8, KNOB * 16))
        paint(SP_X + SP_IN, G1_Y + r * SROW_H + 28, HS_W, HS_H, fn)

    def switch(r, on):
        def fn(px, py):
            c = mix(C_GREEN if on else C_FILL, C_TILE, rr_cover(px, py, SW_W, SW_H, SW_H * 8))
            kx = SW_W * 16 - 16 - 216 if on else 16 + 216
            return mix(C_WHITE, c, disc(px, py, kx, SW_H * 8, 216))
        paint(SP_X + SP_W - SP_IN - SW_W, G2_Y + r * SWROW_H + (SWROW_H - SW_H) // 2,
              SW_W, SW_H, fn)

    rrect(SP_X, G1_Y, SP_W, G1_H, 192, C_TILE, C_BLACK)
    label(G1_Y, 18, "Pointer speed")
    hslider(0, (200 - 50) * 1000 // 350)
    fill(SP_X + SP_IN, G1_Y + SROW_H, SP_W - SP_IN, 1, C_FILL)
    label(G1_Y + SROW_H, 18, "Scroll speed")
    hslider(1, (40 - 20) * 1000 // 32)
    rrect(SP_X, G2_Y, SP_W, G2_H, 192, C_TILE, C_BLACK)
    label(G2_Y, SWROW_H // 2, "Natural scrolling")
    switch(0, True)
    fill(SP_X + SP_IN, G2_Y + SWROW_H, SP_W - SP_IN, 1, C_FILL)
    label(G2_Y + SWROW_H, SWROW_H // 2, "Tap to click")
    switch(1, True)
    fill(SP_X + SP_IN, G2_Y + 2 * SWROW_H, SP_W - SP_IN, 1, C_FILL)
    label(G2_Y + 2 * SWROW_H, SWROW_H // 2, "Left-handed")
    switch(2, LEFT)
    rrect(SP_X, G3_Y, SP_W, G3_H, 192, C_TILE, C_BLACK)
    label(G3_Y, 20, "Dim screen after")
    names = ["15 s", "30 s", "1 min", "5 min"]
    sel, sw = 0, SEG_W // 4
    rrect(SEG_X, SEG_Y, SEG_W, SEG_H, 128, C_FILL, C_TILE)
    rrect(SEG_X + sel * sw + 2, SEG_Y + 2, sw - 4, SEG_H - 4, 112, C_GRAY3, C_FILL)
    for i, n in enumerate(names):
        tw = text_w("font_s", n, 0)
        text(SEG_X + i * sw + (sw - tw) // 2, text_y("font_s", SEG_Y + SEG_H // 2), tw, "L",
             "font_s", n, 0, C_WHITE, C_GRAY3 if i == sel else C_FILL)
    text(0, text_y("font_s", 438), W, "C", "font_s", "Hold the Bluetooth tile to forget its device",
         0, C_GRAY3, C_BLACK)
    rrect(W // 2 - 60, 458, 120, 5, 40, C_GRAY, C_BLACK)


def show(left=False, warn=False, label=None):
    """Set what the home screen shows: strip side and pill."""
    global LEFT, WARN, UI_STRIP_X, STRIP_X, mode
    LEFT, WARN, mode = left, warn, label
    UI_STRIP_X = W - UI_STRIP_W if left else 0
    STRIP_X = UI_STRIP_X + (UI_STRIP_W - STRIP_W) // 2


def main():
    out = ROOT / "docs" / "screens"
    out.mkdir(parents=True, exist_ok=True)
    shots = []

    def save(name):
        img.save(out / f"{name}.png")
        shots.append(img.copy())
        print(out / f"{name}.png")

    show()
    home()
    save("home")
    show(label="Scroll")
    home()
    save("home_scrolling")
    show(left=True, warn=True, label="Battery 9%")
    home()
    save("home_left_handed_low_battery")
    show()
    panel()
    save("control_center")
    settings()
    save("settings")
    pads = []
    for n, (name, _) in enumerate(deck_pages()):
        deck(n)
        save(f"shortcuts_{name.lower()}")
        pads.append(shots.pop())
    shots.append(pads[0])

    def sheet(name, imgs):
        gap = 24
        out_img = Image.new("RGB", (len(imgs) * (W + gap) - gap, H), (255, 255, 255))
        for i, shot in enumerate(imgs):
            out_img.paste(shot, (i * (W + gap), 0))
        out_img.save(out / f"{name}.png")
        print(out / f"{name}.png")

    sheet("overview", shots)
    sheet("shortcut_pad", pads)


if __name__ == "__main__":
    main()
