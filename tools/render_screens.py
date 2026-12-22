"""Render the touchpad's screens to PNGs, for the README.

    python tools/render_screens.py

A Python copy of src/ui.c's painting (same palette, fonts, geometry and
integer maths, from the same font renderer as tools/gen_font.py), so the
pictures match the glass to the pixel. Keep the two in step: a change to a
screen in ui.c wants the same change here, then a re-run. Writes
docs/screens/*.png and docs/screens/overview.png (and the game pad, the
shortcut pad's last page), and the same turned on its side (Settings:
Orientation) as docs/screens/landscape/*.png and overview_landscape.png. The shortcut pad's pages
come straight from src/shortcuts.c and its icons from tools/gen_icons.py,
so they need no copying. Needs Pillow.
"""
import re
import sys
from math import isqrt, pi, sin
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
ST_CY, PCT_W, CONN_W, PILL_W, PILL_H = 20, 35, 33, 88, 24
UI_STRIP_W = 40
LEFT = False  # left-handed: the strip on the right
WARN = False  # the pill is the low-battery warning
UI_STRIP_X = 0
STRIP_W = 16
STRIP_X = UI_STRIP_X + (UI_STRIP_W - STRIP_W) // 2
STRIP_TOP = 52
CC_R16, CC_IN, SUN = 320, 14, 31

# ui.c's struct layout: upright (320 x 480) and on its side (480 x 320).
LAYOUTS = {
    False: dict(
        bt=(20, 52, 134, 134), batt=(166, 52, 134, 134), slider=(20, 198, 134, 210),
        out=(166, 198, 134, 99), scr=(166, 309, 134, 99), deck_btn=(20, 414, 134, 34),
        set_btn=(166, 414, 134, 34), cc_home_y=458, cc_tall=True,
        g1=(20, 44, 280, 96), g2=(20, 148, 280, 180), g3=(20, 336, 280, 110),
        hint_cy=458, set_home_y=470,
        dk_key=88, dk_gx=12, dk_gy=12, dk_x=16, dk_y=52, dk_cols=3, dk_icon_y=14,
        dk_label_cy=70, dots_y=458, dots_cx=160,
        gp_sys_x0=80, gp_sys_y=112, gp_cap_cy=146, gd_x=96, gd_y=340, ga_x=228, ga_y=386,
        gb_x=278, gb_y=300, dl_x=160, dl_y=252, dl_dots_cx=160, dl_dots_y=458,
        ed_pv=(116, 52), ed_col_w=320, ed_sum_cy=158, ed_rm_cy=458, ed_tabs=(16, 174, 288, 30),
        ed_body=(16, 216, 288, 230), ed_mods=(16, 52, 288, 34), ed_sets=(16, 96, 288, 30),
        ed_grid=(16, 140, 288, 296), ed_grid_cols=5, ed_grid_kh=42, ed_combo_cy=456,
        lk_text_y=74, lk_code_cy=196, lk_status_cy=268, lk_btn_y=300, lk_note_cy=446),
    True: dict(
        bt=(20, 52, 138, 103), batt=(20, 167, 138, 103), slider=(170, 52, 138, 218),
        out=(320, 52, 138, 103), scr=(320, 167, 138, 103), deck_btn=(20, 276, 214, 30),
        set_btn=(246, 276, 214, 30), cc_home_y=312, cc_tall=False,
        g1=(16, 44, 216, 96), g2=(244, 44, 220, 180), g3=(16, 148, 216, 110),
        hint_cy=288, set_home_y=306,
        dk_key=80, dk_gx=12, dk_gy=10, dk_x=62, dk_y=40, dk_cols=4, dk_icon_y=10,
        dk_label_cy=64, dots_y=310, dots_cx=240,
        gp_sys_x0=160, gp_sys_y=80, gp_cap_cy=114, gd_x=110, gd_y=210, ga_x=372, ga_y=240,
        gb_x=430, gb_y=158, dl_x=318, dl_y=166, dl_dots_cx=84, dl_dots_y=306,
        ed_pv=(46, 60), ed_col_w=180, ed_sum_cy=166, ed_rm_cy=292, ed_tabs=(176, 52, 288, 30),
        ed_body=(176, 94, 288, 220), ed_mods=(16, 52, 210, 34), ed_sets=(238, 54, 226, 30),
        ed_grid=(16, 98, 448, 218), ed_grid_cols=8, ed_grid_kh=38, ed_combo_cy=0,
        lk_text_y=62, lk_code_cy=150, lk_status_cy=206, lk_btn_y=226, lk_note_cy=296),
}
LAND = False
LAY = LAYOUTS[False]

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


GLOW_SPEC = [(35, 45, 80, 60, 75, 92, 255, 192, 18),
             (6, 94, 65, 45, 72, 0, 224, 255, 51),
             (88, 10, 55, 40, 72, 214, 51, 255, 77)]
GLOWS = []


def glows_init():
    """For the screen's shape, as ui.c's glows_init()."""
    GLOWS.clear()
    for (gx, gy, rx, ry, cut, r, g, b, al) in GLOW_SPEC:
        ex, ey = fade(rx, cut, W), fade(ry, cut, H)
        GLOWS.append((gx * W // 100, gy * H // 100, ex, ey, (256 << 16) // (ex * ex),
                      (256 << 16) // (ey * ey), r, g, b, al))


def orient(land):
    """Turn the screen, as ui.c's apply_orient(): the canvas, the layout, the glows."""
    global W, H, img, PX, LAND, LAY, BATT_X, PCT_X, CONN_X, STRIP_BOTTOM, STRIP_X, UI_STRIP_X
    LAND, LAY = land, LAYOUTS[land]
    W, H = (480, 320) if land else (320, 480)
    img = Image.new("RGB", (W, H))
    PX = img.load()
    BATT_X, PCT_X, CONN_X = W - 39, W - 78, W - 114
    STRIP_BOTTOM = H - 12
    UI_STRIP_X = W - UI_STRIP_W if LEFT else 0
    STRIP_X = UI_STRIP_X + (UI_STRIP_W - STRIP_W) // 2
    glows_init()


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
            if 16 <= x < 16 + 36 and 8 <= y < 12:  # the shortcut pad's corner
                over(c, 255, 255, 255, rr_cover(x - 16, y - 8, 36, 4, 32) * 110 // 16)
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


def tile(b):
    rrect(b[0], b[1], b[2], b[3], CC_R16, C_TILE, C_BLACK)


def labels(b, cy, title, sub):
    """A tile's title, capitals cy below its top, and the grey line under it."""
    text(b[0] + CC_IN, text_y("font_m", b[1] + cy), b[2] - 2 * CC_IN, "L", "font_m", title, 0,
         C_WHITE, C_TILE)
    text(b[0] + CC_IN, text_y("font_s", b[1] + cy + 21), b[2] - 2 * CC_IN, "L", "font_s", sub, 0,
         C_GRAY, C_TILE)


def badge(x, y, d, c, f, s):
    tw = text_w(f, s, 0)
    rrect(x, y, d, d, d * 8, c, C_TILE)
    text(x + (d - tw) // 2, text_y(f, y + d // 2), tw, "L", f, s, 0, C_WHITE, c)


def panel():
    fill(0, 0, W, H, C_BLACK)
    wordmark(C_BLACK)
    status(C_BLACK)
    tall = LAY["cc_tall"]
    lab = 90 if tall else 64
    bt, bat, out, sl, scr = (LAY[k] for k in ("bt", "batt", "out", "slider", "scr"))
    tile(bt)
    badge(bt[0] + CC_IN, bt[1] + (CC_IN if tall else 12), 44 if tall else 36,
          C_BLUE if up else C_FILL, "font_m", "1")
    labels(bt, lab, "Bluetooth", "Connected")
    tile(bat)
    bw = bat[2] - 2 * CC_IN
    text(bat[0] + CC_IN, text_y("font_l", bat[1] + (34 if tall else 26)), bw, "L", "font_l",
         f"{pct}%", 0, C_WHITE, C_TILE)
    rr(bat[0] + CC_IN, bat[1] + (62 if tall else 44), bw, 8, 64, C_WHITE, C_FILL, C_TILE,
       sx=pct * bw // 100)
    labels(bat, lab, "Battery", "On battery")
    tile(out)
    badge(out[0] + CC_IN, out[1] + 12, 36, C_BLUE, "font_s", "BT")
    labels(out, 64, "Bluetooth", "Output")
    SUN_Y = sl[3] - 46
    split = sl[3] - level * sl[3] // 100
    rr(sl[0], sl[1], sl[2], sl[3], CC_R16, C_WHITE, C_FILL, C_BLACK, sy=split)

    def sun(px, py):
        dx, dy = px - SUN // 2, py - SUN // 2
        d2 = dx * dx + dy * dy
        a = disc(px, py, SUN * 8, SUN * 8, 80)
        if 56 <= d2 <= 132 and (abs(dx) <= 1 or abs(dy) <= 1 or abs(dx - dy) <= 1
                                or abs(dx + dy) <= 1):
            a = 16
        return mix(C_GRAY, C_WHITE if py >= split - SUN_Y else C_FILL, a)
    paint(sl[0] + (sl[2] - SUN) // 2, sl[1] + SUN_Y, SUN, SUN, sun)
    tile(scr)

    def moon(px, py):
        a = disc(px, py, 288, 288, 144) * (16 - disc(px, py, 368, 208, 128)) // 16
        return mix(mix(C_WHITE, C_FILL, a), C_TILE, disc(px, py, 288, 288, 288))
    paint(scr[0] + CC_IN, scr[1] + 12, 36, 36, moon)
    labels(scr, 64, "Screen off", "Touch to wake")
    for b, t in ((LAY["deck_btn"], "Shortcuts"), (LAY["set_btn"], "Settings")):
        cy = b[1] + b[3] // 2
        rrect(b[0], b[1], b[2], b[3], 160, C_TILE, C_BLACK)
        text(b[0] + CC_IN, text_y("font_m", cy), 100, "L", "font_m", t, 0, C_WHITE, C_TILE)
        text(b[0] + b[2] - CC_IN - 12, text_y("font_m", cy), 12, "R", "font_m", ">", 0, C_GRAY,
             C_TILE)
    rrect(W // 2 - 60, LAY["cc_home_y"], 120, 5, 40, C_GRAY, C_BLACK)


# --- shortcut pad, read from src/shortcuts.c and src/deck.h ----------------

DK_R16 = 18 * 16


def dots(n, on, cx, y, col_on=C_WHITE, col_off=C_GRAY3):
    x0 = cx - (n - 1) * 7 - 4
    for i in range(n):
        rrect(x0 + i * 14, y - 4, 8, 8, 64, col_on if i == on else col_off, C_BLACK)


# the trackpad before the shortcut pages; the dial, the game pad, the TV
# remote, the music screen and the dashboard after them
EXTRA_PAGES = 6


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


def music_btn():
    """The way to the music screen: a white note on a pink disc."""
    d, y0 = (24, 14) if W > H else (30, 16)
    isz = d * 2 // 3
    at = (d - isz) // 2
    note = gen_icons.render(gen_icons.music).resize((isz, isz), Image.BILINEAR).load()

    def fn(px, py):
        c = mix(RGB(255, 55, 95), RGB(255, 100, 130), py * 16 // d)
        if at <= px < at + isz and at <= py < at + isz:
            c = mix(C_WHITE, c, note[px - at, py - at] * 16 // 255)
        return mix(c, C_BLACK, disc(px, py, d * 8, d * 8, d * 8))
    paint(W - 16 - d, y0, d, d, fn)


def deck(n):
    pages = deck_pages()
    name, keys = pages[n]
    fill(0, 0, W, H, C_BLACK)
    text(20, text_y("font_m", 22), 200, "L", "font_m", name, 0, C_WHITE, C_BLACK)
    rrect(W - 16 - 36, 8, 36, 4, 32, C_GRAY, C_BLACK)
    music_btn()
    DK_KEY, cols = LAY["dk_key"], LAY["dk_cols"]
    for i, (label, icon, colour) in enumerate(keys):
        x = LAY["dk_x"] + i % cols * (DK_KEY + LAY["dk_gx"])
        y = LAY["dk_y"] + i // cols * (DK_KEY + LAY["dk_gy"])
        lx = (DK_KEY - text_w("font_s", label, 0)) // 2
        ly = text_y("font_s", LAY["dk_label_cy"])
        ip = ICON_BITS[icon]

        def fn(px, py, label=label, colour=colour, lx=lx, ly=ly, ip=ip):
            ix, iy = px - (DK_KEY - gen_icons.SIZE) // 2, py - LAY["dk_icon_y"]
            if 0 <= ix < gen_icons.SIZE and 0 <= iy < gen_icons.SIZE:
                a = (ip[ix, iy] * 15 + 127) // 255
            else:
                a = text_ink("font_s", label, 0, lx, ly, px, py)
            c = mix(C_WHITE, colour, a + (a >> 3))
            return mix(c, C_BLACK, rr_cover(px, py, DK_KEY, DK_KEY, DK_R16))
        paint(x, y, DK_KEY, DK_KEY, fn)
    dots(len(pages) + EXTRA_PAGES, n + 1, LAY["dots_cx"], LAY["dots_y"])


SP_IN, SROW_H, SWROW_H, CHROW_H, LABEL_W = 16, 48, 36, 54, 140
HS_H, KNOB, SW_W, SW_H, SEG_H = 26, 11, 51, 31, 28
ORIENT = 0  # the Orientation choice shown: 0 Vertical, 1 Left, 2 Right


def settings():
    fill(0, 0, W, H, C_BLACK)
    tw = text_w("font_m", "Settings", 0)
    text(12, text_y("font_m", 22), 70, "L", "font_m", "< Back", 0, C_BLUE, C_BLACK)
    text((W - tw) // 2, text_y("font_m", 22), tw, "L", "font_m", "Settings", 0, C_WHITE, C_BLACK)
    g1, g2, g3 = LAY["g1"], LAY["g2"], LAY["g3"]
    HS_W = g1[2] - 2 * SP_IN
    SEG_X, SEG_W = g3[0] + SP_IN, g3[2] - 2 * SP_IN

    def label(g, y, cy, t):
        text(g[0] + SP_IN, text_y("font_m", y + cy), LABEL_W, "L", "font_m", t, 0, C_WHITE,
             C_TILE)

    def divider(g, y):
        fill(g[0] + SP_IN, y, g[2] - SP_IN, 1, C_FILL)

    def hslider(r, v):
        vx = KNOB + v * (HS_W - 2 * KNOB) // 1000
        ty = HS_H // 2 - 2

        def fn(px, py):
            c = C_TILE
            if KNOB - 2 <= px < HS_W - KNOB + 2 and ty <= py < ty + 4:
                c = mix(C_BLUE if px < vx else C_FILL, C_TILE,
                        rr_cover(px - (KNOB - 2), py - ty, HS_W - 2 * KNOB + 4, 4, 32))
            return mix(C_WHITE, c, disc(px, py, vx * 16 + 8, HS_H * 8, KNOB * 16))
        paint(g1[0] + SP_IN, g1[1] + r * SROW_H + SROW_H - HS_H, HS_W, HS_H, fn)

    def switch(r, on):
        def fn(px, py):
            c = mix(C_GREEN if on else C_FILL, C_TILE, rr_cover(px, py, SW_W, SW_H, SW_H * 8))
            kx = SW_W * 16 - 16 - 216 if on else 16 + 216
            return mix(C_WHITE, c, disc(px, py, kx, SW_H * 8, 216))
        paint(g2[0] + g2[2] - SP_IN - SW_W, g2[1] + r * SWROW_H + (SWROW_H - SW_H) // 2,
              SW_W, SW_H, fn)

    def choice(r, names, sel):
        sw, y = SEG_W // len(names), g3[1] + r * CHROW_H + 25
        rrect(SEG_X, y, SEG_W, SEG_H, 128, C_FILL, C_TILE)
        rrect(SEG_X + sel * sw + 2, y + 2, sw - 4, SEG_H - 4, 112, C_GRAY3, C_FILL)
        for i, n in enumerate(names):
            tw = text_w("font_s", n, 0)
            text(SEG_X + i * sw + (sw - tw) // 2, text_y("font_s", y + SEG_H // 2), tw, "L",
                 "font_s", n, 0, C_WHITE, C_GRAY3 if i == sel else C_FILL)

    rrect(g1[0], g1[1], g1[2], g1[3], 192, C_TILE, C_BLACK)
    for r, (t, v) in enumerate((("Pointer speed", (200 - 50) * 1000 // 350),
                                ("Scroll speed", (40 - 20) * 1000 // 32))):
        if r:
            divider(g1, g1[1] + r * SROW_H)
        label(g1, g1[1] + r * SROW_H, 14, t)
        hslider(r, v)
    rrect(g2[0], g2[1], g2[2], g2[3], 192, C_TILE, C_BLACK)
    for r, (t, on) in enumerate((("Natural scrolling", False), ("Tap to click", True),
                                 ("Left-handed", LEFT), ("Palm guard", True),
                                 ("Smooth motion", False))):
        if r:
            divider(g2, g2[1] + r * SWROW_H)
        label(g2, g2[1] + r * SWROW_H, SWROW_H // 2, t)
        switch(r, on)
    rrect(g3[0], g3[1], g3[2], g3[3], 192, C_TILE, C_BLACK)
    for r, t in enumerate(("Dim screen after", "Orientation")):
        if r:
            divider(g3, g3[1] + r * CHROW_H)
        label(g3, g3[1] + r * CHROW_H, 15, t)
    choice(0, ["15 s", "30 s", "1 min", "5 min"], 0)
    choice(1, ["Vertical", "Left", "Right"], ORIENT)
    text(0, text_y("font_s", LAY["hint_cy"]), W, "C", "font_s",
         "Hold the Bluetooth tile to forget its device", 0, C_GRAY3, C_BLACK)
    rrect(W // 2 - 60, LAY["set_home_y"], 120, 5, 40, C_GRAY, C_BLACK)


# --- game pad, as ui.c draws it (the shortcut pad's last page) ---
GP_SYS_R = 22         # Games, Back, Start: small round buttons (where: LAY)
GD_R, GD_CORE = 86, 24  # the D-pad
GA_R, GB_R = 42, 38
M_TOP, M_BOT = (74, 74, 80), (30, 30, 34)  # glass, lit from above (8-bit: dithered)
M_RIM_TOP, M_RIM_BOT = (136, 136, 144), (50, 50, 56)
M_DOWN, M_INK = RGB(236, 236, 242), RGB(18, 18, 20)
M_ARROW, M_DIV, M_CORE = RGB(168, 168, 176), RGB(22, 22, 24), RGB(26, 26, 28)


def cdiv(a, b):
    """C's integer division (towards zero)."""
    q = abs(a) // abs(b)
    return q if (a >= 0) == (b >= 0) else -q


def seg_ink(px, py, ax, ay, bx, by, w16):
    """A round-capped stroke w16/16 px wide from a to b (1/16 px), 0-16."""
    x, y = px * 16 + 8, py * 16 + 8
    dx, dy = bx - ax, by - ay
    t = clamp(cdiv(((x - ax) * dx + (y - ay) * dy) * 256, dx * dx + dy * dy), 0, 256)
    qx, qy = ax + cdiv(dx * t, 256), ay + cdiv(dy * t, 256)
    return clamp(w16 // 2 + 8 - isqrt((x - qx) ** 2 + (y - qy) ** 2), 0, 16)


def tri_ink(u16, v16, tip16, len16, half16):
    """A triangle pointing along u: tip at tip16, base len16 back, half16 wide there."""
    if u16 > tip16 + 8 or u16 < tip16 - len16:
        return 0
    return clamp(cdiv((tip16 - u16) * half16, len16) - v16 + 8, 0, 16)


def shade(top, bot, px, py, h):
    """top at row 0 to bot at row h, ordered-dithered to RGB565 so the few
    shades of dark grey it has don't show as bands."""
    t = py * 256 // h
    d = BAYER[py & 3][px & 3]
    r, g, b = (a + cdiv((z - a) * t, 256) for a, z in zip(top, bot))
    return (min(31, (r + (d >> 1)) >> 3) << 11 | min(63, (g + (d >> 2)) >> 2) << 5
            | min(31, (b + (d >> 1)) >> 3))


def glass(px, py, h):
    """The resting surface, lighter at the top."""
    return shade(M_TOP, M_BOT, px, py, h)


def rim(px, py, h):
    return shade(M_RIM_TOP, M_RIM_BOT, px, py, h)


def round_btn(cx, cy, r, ink_fn, down):
    def fn(px, py):
        dx, dy = px * 16 + 8 - r * 16, py * 16 + 8 - r * 16
        d = isqrt(dx * dx + dy * dy)
        cov = clamp(r * 16 + 8 - d, 0, 16)
        if not cov:
            return C_BLACK
        if down:
            c, ink = M_DOWN, M_INK
        else:
            c = glass(px, py, 2 * r)
            c = mix(rim(px, py, 2 * r), c, clamp(d - (r * 16 - 24), 0, 16))
            ink = C_WHITE
        a = ink_fn(px, py)
        return mix(mix(ink, c, a), C_BLACK, cov)
    paint(cx - r, cy - r, 2 * r, 2 * r, fn)


def letter_ink(s, r):
    lx = r - text_w("font_l", s, 0) // 2
    ly = text_y("font_l", r)

    def ink(px, py):
        a = text_ink("font_l", s, 0, lx, ly, px, py)
        return a + (a >> 3)
    return ink


def grid_ink(px, py):
    """Games: four rounded squares, 8 px with a 4 px gap."""
    x, y = px - (GP_SYS_R - 10), py - (GP_SYS_R - 10)
    if not (0 <= x < 20 and 0 <= y < 20) or 8 <= x < 12 or 8 <= y < 12:
        return 0
    return rr_cover(x % 12, y % 12, 8, 8, 40)


def chevron_ink(px, py):
    """Back: a chevron pointing left."""
    c = GP_SYS_R * 16
    return max(seg_ink(px, py, c + 48, c - 136, c - 72, c, 56),
               seg_ink(px, py, c - 72, c, c + 48, c + 136, 56))


def play_ink(px, py):
    """Start: a play triangle."""
    c = GP_SYS_R * 16
    u, v = px * 16 + 8 - c + 40, abs(py * 16 + 8 - c)
    return tri_ink(u, v, 168, 240, 144)


def dpad(down):
    r = GD_R

    def fn(px, py):
        dx, dy = px * 16 + 8 - r * 16, py * 16 + 8 - r * 16
        d = isqrt(dx * dx + dy * dy)
        cov = clamp(r * 16 + 8 - d, 0, 16)
        if not cov:
            return C_BLACK
        vert = abs(dy) >= abs(dx)
        way = ("up" if dy < 0 else "down") if vert else ("left" if dx < 0 else "right")
        c = glass(px, py, 2 * r)
        if way == down and d > GD_CORE * 16:
            c = mix(C_WHITE, c, 5)  # the held quarter
        # dividers along the diagonals, fading out at the core
        line = cdiv(abs(abs(dx) - abs(dy)) * 181, 256)
        c = mix(M_DIV, c, clamp(20 - line, 0, 12) if d > GD_CORE * 16 else 0)
        # the core, sunk
        c = mix(M_CORE, c, clamp(GD_CORE * 16 + 8 - d, 0, 16))
        c = mix(rim(px, py, 2 * r), c, clamp(d - (r * 16 - 24), 0, 16))
        u, v = (abs(dy), abs(dx)) if vert else (abs(dx), abs(dy))
        a = tri_ink(u, v, (r - 17) * 16, 14 * 16, 11 * 16)
        c = mix(C_WHITE if way == down else M_ARROW, c, a)
        return mix(c, C_BLACK, cov)
    paint(LAY["gd_x"] - r, LAY["gd_y"] - r, 2 * r, 2 * r, fn)


def gamepad(down=None, dongle=True, connected=True):
    fill(0, 0, W, H, C_BLACK)
    text(20, text_y("font_m", 22), 92, "L", "font_m", "Game Pad", 0, C_WHITE, C_BLACK)
    rrect(W - 16 - 36, 8, 36, 4, 32, C_GRAY, C_BLACK)
    dot = C_GREEN if not dongle or connected else C_GRAY3
    status = ("NEXUS connected" if connected else "NEXUS not connected") if dongle \
        else "Arrows, X, Z, Enter, Esc"
    rrect(20, 42, 8, 8, 64, dot, C_BLACK)
    text(34, text_y("font_s", 46), 220, "L", "font_s", status, 0, C_GRAY, C_BLACK)
    for i, (name, ink) in enumerate((("Games", grid_ink), ("Back", chevron_ink),
                                     ("Start", play_ink))):
        x = LAY["gp_sys_x0"] + i * 80
        off = not dongle and name == "Games"
        round_btn(x, LAY["gp_sys_y"], GP_SYS_R, (lambda px, py: 0) if off else ink,
                  down == name)
        text(x - 40, text_y("font_s", LAY["gp_cap_cy"]), 80, "C", "font_s", name, 0,
             C_GRAY3 if off else C_GRAY, C_BLACK)
    dpad(down)
    round_btn(LAY["gb_x"], LAY["gb_y"], GB_R, letter_ink("B", GB_R), down == "B")
    round_btn(LAY["ga_x"], LAY["ga_y"], GA_R, letter_ink("A", GA_R), down == "A")
    n = len(deck_pages()) + EXTRA_PAGES
    dots(n, n - 3, LAY["dots_cx"], LAY["dots_y"])


# --- jog dial, as ui.c draws it (the page before the game pad) ---
HB, NSEG = 150, 24  # the HUD's half square; its centre: LAY
DL_LIST_Y, DL_LIST_H = 140, 36  # on its side: the modes down the left
# name, step; the mode's colour, its light tone, the accent, the background's top
DL_MODES = (("SCROLL", 43, (40, 200, 255), (190, 245, 255), (255, 170, 40), (8, 20, 34)),
            ("TABS", 85, (150, 120, 255), (225, 215, 255), (60, 215, 255), (16, 12, 34)),
            ("VOL", 43, (60, 240, 160), (200, 255, 225), (255, 205, 70), (6, 24, 22)),
            ("ZOOM", 57, (255, 170, 40), (255, 235, 190), (40, 200, 255), (26, 16, 6)))
HUD_BG_BOT, HUD_WHITE = (2, 6, 12), (255, 255, 255)
SIN_Q = [round(4096 * sin(i * pi / 128)) for i in range(65)]  # dial.h's table


def dial_sin(a):
    a &= 1023
    f = a & 255
    if a & 256:
        f = 256 - f
    if f >= 256:
        s = SIN_Q[64]
    else:
        lo, hi = SIN_Q[f >> 2], SIN_Q[(f >> 2) + 1]
        s = lo + cdiv((hi - lo) * (f & 3), 4)
    return -s if a & 512 else s


def dial_point(a, r16, cx16, cy16):
    return cx16 + cdiv(r16 * dial_sin(a), 4096), cy16 - cdiv(r16 * dial_sin(a + 256), 4096)


def dial_angle(dx, dy):
    x, y = dx, -dy
    ax, ay = abs(x), abs(y)
    if not ax and not ay:
        return 0
    t = cdiv(min(ax, ay) * 256, max(ax, ay))
    a = cdiv(128 * t + cdiv(40 * t * (256 - t), 256), 256)
    o = a if ay >= ax else 256 - a
    if x >= 0:
        return o if y >= 0 else 512 - o
    return 512 + o if y < 0 else (1024 - o) & 1023


def dial_delta(a, b):
    d = (b - a) & 1023
    return d - 1024 if d >= 512 else d


def lite(c, col, a):
    return tuple(min(255, x + cdiv(y * a, 256)) for x, y in zip(c, col))


def pack(c, x, y):
    d = BAYER[y & 3][x & 3]
    return (min(255, c[0] + (d >> 1)) >> 3 << 11 | min(255, c[1] + (d >> 2)) >> 2 << 5
            | min(255, c[2] + (d >> 1)) >> 3)


def ramp(v):
    return clamp(v, 0, 256)


def ring_band(d, lo, hi):
    return cdiv(ramp((d - lo * 16 + 8) * 16) * ramp((hi * 16 + 8 - d) * 16), 256)


def ring_line(d, rad, w16):
    return ramp((w16 + 8 - abs(d - rad * 16)) * 16)


def arc16(u, d, n):
    return cdiv(cdiv(u * d, 64) * 6283, 16000 * n)


def hud_bg(mode, x, y):
    top = DL_MODES[mode][5]
    t = y * 256 // H
    c = tuple(a + cdiv((b - a) * t, 256) for a, b in zip(top, HUD_BG_BOT))
    if x % 20 == 0 or y % 20 == 0:
        c = lite(c, tuple(v * 2 for v in top), 70)
    return c


def seg_level(s, lit, turn):
    behind = (lit - s) * turn % NSEG
    return (256, 170, 105, 60)[behind] if behind < 4 else 34


SPOKES = ((3547, -2048), (0, 4096), (-3547, -2048))  # 60, 180, 300 degrees: (sin, -cos)


HUD_RAD = {}


def hud_rad(mode):
    """The light that depends only on distance, by 1/8 px, as ui.c's hud_rad[]."""
    if mode not in HUD_RAD:
        _, _, tint, ice, _, _ = DL_MODES[mode]
        table = []
        for i in range(150 * 8 + 1):
            d = i * 2 + 1
            c = (0, 0, 0)
            c = lite(c, tint, ring_line(d, 126, 8) * 120 // 256)
            c = lite(c, tint, ramp(256 - cdiv(abs(d - 112 * 16) * 256, 14 * 16)) * 18 // 256)
            c = lite(c, tint, ring_line(d, 90, 8) * 150 // 256)
            c = lite(c, tint, ring_line(d, 58, 8) * 160 // 256)
            c = lite(c, tint, ring_line(d, 46, 6) * 110 // 256)
            if d < 44 * 16:
                c = lite(c, tint, ramp(256 - d * 256 // (44 * 16)) * 200 // 256)
                c = lite(c, ice, ramp(256 - d * 256 // (24 * 16)))
                c = lite(c, HUD_WHITE, ramp(256 - d * 256 // (12 * 16)))
            table.append(c)
        HUD_RAD[mode] = table
    return HUD_RAD[mode]


def hud_light(mode, dx, dy, d):
    """All but the segments, as ui.c's hud_light()."""
    _, _, tint, ice, accent, _ = DL_MODES[mode]
    c = hud_rad(mode)[d >> 1]
    outer, arcs = 127 * 16 <= d <= 146 * 16, 95 * 16 <= d <= 100 * 16
    inner = 63 * 16 <= d <= 71 * 16
    a = dial_angle(dx, dy) if outer or arcs or inner else 0
    if outer:
        t = cdiv(a * 72 + 512, 1024)
        b = ring_band(d, 136 if t % 6 else 129, 144)
        if b:
            ink = clamp(20 - arc16(abs(a * 72 - t * 1024), d, 72) + 8, 0, 16) * 16
            q = t % 18 == 0
            c = lite(c, accent if q else tint, cdiv(ink * (230 if q else 150), 256) * b // 256)
    if arcs:
        b, off = ring_band(d, 96, 99), 456 - abs(a * 4 % 1024 - 512)
        if b and off > 0:
            c = lite(c, accent, b * 210 // 256 * clamp(arc16(off // 4, d, 1) + 8, 0, 16) // 16)
    if 40 * 16 <= d <= 90 * 16:
        for ux, uy in SPOKES:
            if dx * ux + dy * uy <= 0:
                continue
            off = cdiv(abs(dx * uy - dy * ux), 4096)
            u = 86 * 16 - d
            c = lite(c, tint, clamp(10 - off + 8, 0, 16) * 9)
            if 0 <= u <= 12 * 16:
                c = lite(c, ice, clamp(cdiv(u * 8, 12) - off + 8, 0, 16) * 12)
    if inner:
        b, t = ring_band(d, 64, 70), cdiv(a * 48 + 512, 1024)
        if b:
            e = arc16(abs(a * 48 - t * 1024), d, 48)
            c = lite(c, tint, clamp(14 - e + 8, 0, 16) * 16 * b // 256 * 140 // 256)
    return c


def hud(mode, lit, turn):
    _, _, tint, ice, _, _ = DL_MODES[mode]

    DL_X, DL_Y = LAY["dl_x"], LAY["dl_y"]

    def fn(px, py):
        x, y = DL_X - HB + px, DL_Y - HB + py
        c = hud_bg(mode, x, y)
        dx, dy = px * 16 + 8 - HB * 16, py * 16 + 8 - HB * 16
        d = isqrt(dx * dx + dy * dy)
        if d > 150 * 16:
            return pack(c, x, y)
        lt = hud_light(mode, dx, dy, d)
        b = ring_band(d, 104, 120)
        if b:
            a = dial_angle(dx, dy)
            s, f = a * NSEG // 1024, a * NSEG % 1024
            gap = clamp(arc16(min(f, 1024 - f), d, NSEG) - 32 + 8, 0, 16) * 16
            lv = seg_level(s, lit, turn)
            k = b * gap // 256 * lv // 256
            lt = lite(lt, tint, k)
            if lv == 256:
                lt = lite(lt, ice, k * 2 // 3)
        return pack(tuple(min(255, u + v) for u, v in zip(c, lt)), x, y)
    paint(DL_X - HB, DL_Y - HB, 2 * HB, 2 * HB, fn)


def hud_ink(mode, x, y, w, h, ink_fn, col):
    def fn(px, py):
        c = hud_bg(mode, x + px, y + py)
        k = ink_fn(px, py)
        k += k >> 3
        c = tuple(u + cdiv((v - u) * k, 16) for u, v in zip(c, col))
        return pack(c, x + px, y + py)
    paint(x, y, w, h, fn)


def hud_text(mode, x, cy, w, al, f, s, track, col):
    tw = text_w(f, s, track)
    x0 = 0 if al == "L" else (w - tw) // 2 if al == "C" else w - tw
    y = text_y(f, cy)
    hud_ink(mode, x, y, w, FONTS[f][0], lambda px, py: text_ink(f, s, track, x0, 0, px, py), col)


def hud_rect(mode, x, y, w, h, r16, col):
    hud_ink(mode, x, y, w, h, (lambda px, py: rr_cover(px, py, w, h, r16) * 15 // 16) if r16
            else (lambda px, py: 15), col)


def dial_page(mode=0, knob=60, turn=1):
    name, _, tint, ice, accent, _ = DL_MODES[mode]
    hud_ink(mode, 0, 0, W, H, lambda px, py: 0, (0, 0, 0))
    hud(mode, knob * NSEG // 1024, turn)
    hud_text(mode, 16, 22, 150, "L", "font_m", "JOG DIAL", 3, ice)
    hud_text(mode, 16, 44, 200, "L", "font_s", "MODE: " + name, 2, tint)
    hud_text(mode, 16, 62, 220, "L", "font_s", "TAP CORE TO SWITCH", 1,
             tuple(v // 2 for v in tint))
    hud_rect(mode, W - 16 - 36, 8, 36, 4, 32, (136, 136, 142))
    deg = "%03d DEG" % (knob * 360 // 1024)
    if LAND:
        hud_text(mode, 16, 88, 140, "L", "font_s", deg, 2, accent)
    else:
        hud_text(mode, 222, 44, 82, "R", "font_s", deg, 2, accent)
    sw = (W - 32) // 4
    for i, m in enumerate(DL_MODES):
        on = i == mode
        col = ice if on else tuple(v * 2 // 5 for v in tint)
        bar = accent if on else tuple(v // 5 for v in tint)
        if LAND:
            cy = DL_LIST_Y + i * DL_LIST_H
            hud_text(mode, 16, cy, 136, "L", "font_s", m[0], 2, col)
            hud_rect(mode, 16, cy + 12, 60, 2, 0, bar)
        else:
            hud_text(mode, 16 + i * sw, 418, sw, "C", "font_s", m[0], 2, col)
            hud_rect(mode, 16 + i * sw + 16, 432, sw - 32, 2, 0, bar)
    n = len(deck_pages()) + EXTRA_PAGES
    x0 = LAY["dl_dots_cx"] - (n - 1) * 7 - 4
    for i in range(n):
        hud_rect(mode, x0 + i * 14, LAY["dl_dots_y"] - 4, 8, 8, 64,
                 HUD_WHITE if i == n - 4 else (50, 80, 100))


# --- the button editor, as ui_edit.c draws it (hold a shortcut button) ---
ED_PV, ACT_ROW_H, KB_H, KB_GAP = 88, 64, 38, 5
KB_TALL = 4 * KB_H + 3 * KB_GAP
ED_COLOURS = [(10, 132, 255), (94, 92, 230), (191, 90, 242), (255, 55, 95), (255, 69, 58),
              (255, 149, 0), (214, 170, 0), (40, 180, 80), (0, 175, 160), (40, 160, 190),
              (172, 142, 104), (88, 88, 92)]
KEY_SETS = [("ABC", list("ABCDEFGHIJKLMNOPQRSTUVWXYZ")),
            ("123", list("1234567890-=[]\\;'`,./")),
            ("F", [f"F{i}" for i in range(1, 25)]),
            ("Media", ["Play", "Next", "Prev", "Stop", "Vol +", "Vol -", "Mute", "Brt +",
                       "Brt -", "Calc", "Mail", "Home", "Search"]),
            ("Nav", ["Up", "Down", "Left", "Right", "Home", "End", "PgUp", "PgDn", "Ins", "Del",
                     "Esc", "Tab", "Enter", "Bksp", "Space", "PrtSc", "Menu", "Pause"])]
KB_ROWS = [["qwertyuiop", "asdfghjkl", "zxcvbnm"], ["1234567890", "-/:;()&@\"", ".,?!'_=\\"]]
RUN_CHARS = set("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 .-_/?:\\=&")
TICK = [(4, 9, 8, 13), (8, 13, 14, 5)]
SHIFT_ART = [(9, 2, 2, 9), (9, 2, 16, 9), (5, 9, 5, 16), (13, 9, 13, 16), (5, 16, 13, 16),
             (2, 9, 5, 9), (13, 9, 16, 9)]
BKSP_ART = [(7, 3, 2, 9), (2, 9, 7, 15), (7, 3, 19, 3), (7, 15, 19, 15), (19, 3, 19, 15),
            (10, 6, 15, 12), (15, 6, 10, 12)]


def button_tile(x, y, size, label, icon, colour):
    """A shortcut button at any size, as draw_tile()."""
    ip, icon_y = ICON_BITS[icon], size * 14 // 88
    lx, ly = (size - text_w("font_s", label, 0)) // 2, text_y("font_s", size * 70 // 88)

    def fn(px, py):
        ix, iy = px - (size - gen_icons.SIZE) // 2, py - icon_y
        if 0 <= ix < gen_icons.SIZE and 0 <= iy < gen_icons.SIZE:
            a = (ip[ix, iy] * 15 + 127) // 255
        else:
            a = text_ink("font_s", label, 0, lx, ly, px, py)
        c = mix(C_WHITE, colour, a + (a >> 3))
        return mix(c, C_BLACK, rr_cover(px, py, size, size, DK_R16))
    paint(x, y, size, size, fn)


def ed_cap(x, y, w, h, label, on=False, dim=False):
    face = C_BLUE if on else C_FILL
    f = "font_m" if len(label) <= 2 else "font_s"
    rrect(x, y, w, h, 96, face, C_BLACK)
    tw = text_w(f, label, 0)
    text(x + (w - tw) // 2, text_y(f, y + h // 2), tw, "L", f, label, 0,
         C_GRAY3 if dim else C_WHITE, face)


def strokes(x, y, w, h, segs, bg, w16=36):
    def fn(px, py):
        return mix(C_WHITE, bg, max(seg_ink(px, py, a * 16, b * 16, c * 16, d * 16, w16)
                                    for a, b, c, d in segs))
    paint(x, y, w, h, fn)


def sym_cap(x, y, w, h, art, aw, on=False):
    face = C_BLUE if on else C_FILL
    rrect(x, y, w, h, 96, face, C_BLACK)
    strokes(x + (w - aw) // 2, y + (h - 19) // 2, aw, 19, art, face)


def ed_header(title, left, right):
    text(12, text_y("font_m", 22), 90, "L", "font_m", left, 0, C_BLUE, C_BLACK)
    tw = text_w("font_m", title, 0)
    text((W - tw) // 2, text_y("font_m", 22), tw, "L", "font_m", title, 0, C_WHITE, C_BLACK)
    if right:
        text(W - 102, text_y("font_m", 22), 90, "R", "font_m", right, 0, C_BLUE, C_BLACK)


def segmented(b, names, sel):
    x, y, w, h = b
    sw = w // len(names)
    rrect(x, y, w, h, 128, C_FILL, C_BLACK)
    rrect(x + sel * sw + 2, y + 2, sw - 4, h - 4, 112, C_GRAY3, C_FILL)
    for i, n in enumerate(names):
        tw = text_w("font_s", n, 0)
        text(x + i * sw + (sw - tw) // 2, text_y("font_s", y + h // 2), tw, "L", "font_s", n, 0,
             C_WHITE, C_GRAY3 if i == sel else C_FILL)


def keyboard(x, y, w, layer=0, run=False):
    kw = min((w - 36) // 10, 40)
    for r, row in enumerate(KB_ROWS[layer]):
        rx = x + (w - (len(row) * kw + (len(row) - 1) * 4)) // 2
        if r == 2:
            if layer == 0:
                sym_cap(x, y, 42, KB_H, SHIFT_ART, 19)
            else:
                ed_cap(x, y, 42, KB_H, "", dim=True)
            sym_cap(x + w - 42, y, 42, KB_H, BKSP_ART, 22)
        for i, c in enumerate(row):
            ed_cap(rx + i * (kw + 4), y, kw, KB_H, c, dim=run and c not in RUN_CHARS)
        y += KB_H + KB_GAP
    ed_cap(x, y, 66, KB_H, "ABC" if layer else "123")
    ed_cap(x + 70, y, w - 70, KB_H, "space")


def field(x, y, w, value, limit):
    rrect(x, y, w, 40, 160, C_TILE, C_BLACK)
    cnt = f"{len(value)}/{limit}"
    cw = text_w("font_s", cnt, 0)
    text(x + 12, text_y("font_m", y + 20), w - 30 - cw, "L", "font_m", value + "|", 0, C_WHITE,
         C_TILE)
    text(x + w - 12 - cw, text_y("font_s", y + 20), cw, "L", "font_s", cnt, 0, C_GRAY, C_TILE)


def editor(tab, label="Undo", icon=3, colour=RGB(94, 92, 230), does="Sends Ctrl+Z",
           combo="Ctrl+Z", icon_page=0):
    """Edit button, one tab showing."""
    fill(0, 0, W, H, C_BLACK)
    ed_header("Edit button", "Cancel", "Done")
    button_tile(*LAY["ed_pv"], ED_PV, label, icon, colour)
    cw = LAY["ed_col_w"]
    text(0, text_y("font_s", LAY["ed_sum_cy"]), cw, "C", "font_s", does, 0, C_GRAY, C_BLACK)
    text(0, text_y("font_m", LAY["ed_rm_cy"]), cw, "C", "font_m", "Remove", 0, C_RED, C_BLACK)
    segmented(LAY["ed_tabs"], ["Action", "Icon", "Colour", "Label"], tab)
    bx, by, bw, bh = LAY["ed_body"]
    if tab == 0:
        rows = [("Built-in shortcut", "Copy, media, apps and more"), ("Key combo", combo),
                ("App or link", "Typed into Run (Win+R)")]
        rrect(bx, by, bw, 3 * ACT_ROW_H, 192, C_TILE, C_BLACK)
        for i, (t, sub) in enumerate(rows):
            y = by + i * ACT_ROW_H
            if i:
                fill(bx + 44, y, bw - 44, 1, C_FILL)
            if i == 1:
                rrect(bx + 14, y + ACT_ROW_H // 2 - 9, 18, 18, 144, C_BLUE, C_TILE)
                strokes(bx + 14, y + ACT_ROW_H // 2 - 9, 18, 18, TICK, C_BLUE, 40)
            text(bx + 44, text_y("font_m", y + 24), bw - 80, "L", "font_m", t, 0, C_WHITE, C_TILE)
            text(bx + 44, text_y("font_s", y + 45), bw - 80, "L", "font_s", sub, 0, C_GRAY, C_TILE)
            text(bx + bw - 24, text_y("font_m", y + ACT_ROW_H // 2), 12, "L", "font_m", ">", 0,
                 C_GRAY3, C_TILE)
    elif tab == 1:
        segmented((bx, by, bw, 30), ["Small", "Normal", "Large"], 1)
        x0 = bx + (bw - (6 * 44 + 5 * 4)) // 2
        for i in range(18):
            n = icon_page * 18 + i
            if n >= len(ICON_BITS):
                break
            x, y = x0 + i % 6 * 48, by + 42 + i // 6 * 48
            bg = C_BLUE if n == icon else C_TILE
            rrect(x, y, 44, 44, 160, bg, C_BLACK)
            ip = ICON_BITS[n]

            def fn(px, py, ip=ip, bg=bg):
                a = (ip[px + 2, py + 2] * 15 + 127) // 255
                return mix(C_WHITE, bg, a + (a >> 3))
            paint(x + 4, y + 4, 36, 36, fn)
        dots((len(ICON_BITS) + 17) // 18, icon_page, bx + bw // 2, by + bh - 10)
    elif tab == 2:
        segmented((bx, by, bw, 30), ["Button", "Title"], 0)
        cell = bw // 7
        for i, rgb in enumerate(ED_COLOURS):
            cx, cy = bx + i % 7 * cell + cell // 2, by + 42 + 20 + i // 7 * 50
            c, on = RGB(*rgb), RGB(*rgb) == colour

            def fn(px, py, c=c, on=on):
                ring = min(disc(px, py, 320, 320, 320), 16 - disc(px, py, 320, 320, 288)) if on \
                    else 0
                if ring > 0:
                    return mix(C_WHITE, C_BLACK, ring)
                return mix(c, C_BLACK, disc(px, py, 320, 320, 256))
            paint(cx - 20, cy - 20, 40, 40, fn)
    else:
        field(bx, by, bw, label, 11)
        keyboard(bx, by + 52, bw)


def key_combo(mods=("Ctrl",), key="Z", kset=0):
    fill(0, 0, W, H, C_BLACK)
    ed_header("Key combo", "< Back", None)
    mx, my, mw, mh = LAY["ed_mods"]
    w = (mw - 18) // 4
    for i, m in enumerate(["Ctrl", "Shift", "Alt", "Win"]):
        ed_cap(mx + i * (w + 6), my, w, mh, m, on=m in mods)
    segmented(LAY["ed_sets"], [n for n, _ in KEY_SETS], kset)
    gx, gy, gw, _ = LAY["ed_grid"]
    cols, kh = LAY["ed_grid_cols"], LAY["ed_grid_kh"]
    kw = (gw - (cols - 1) * 6) // cols
    for i, k in enumerate(KEY_SETS[kset][1]):
        ed_cap(gx + i % cols * (kw + 6), gy + i // cols * (kh + 6), kw, kh, k, on=k == key)
    if LAY["ed_combo_cy"]:
        shown = "+".join(list(mods) + [key])
        text(0, text_y("font_m", LAY["ed_combo_cy"]), W, "C", "font_m", shown, 0, C_WHITE,
             C_BLACK)


def app_or_link(value="claude:"):
    fill(0, 0, W, H, C_BLACK)
    ed_header("App or link", "< Back", None)
    field(16, 56, W - 32, value, 47)
    hint = ("Typed into Windows' Run box (Win+R): an app, a link, or an app's link" if W > 400
            else "Typed into Windows' Run box (Win+R)")
    text(0, text_y("font_s", 112), W, "C", "font_s", hint, 0, C_GRAY, C_BLACK)
    keyboard(16, H - KB_TALL - 12, W - 32, run=True)


def edit_from_pc(code="482 915", status="Waiting for your computer", status_c=C_GRAY,
                 button="Stop", button_c=C_RED):
    """Edit from PC (ui_link.c): the Bluetooth editor's window, as the dongle's peripheral."""
    fill(0, 0, W, H, C_BLACK)
    ed_header("Edit from PC", "< Back", None)
    for i, t in enumerate(("On your computer, in Anastasia UI:",
                           "Touchpad shortcuts > Connect over Bluetooth,",
                           "pick NEXUS Touchpad, then enter this code:")):
        text(0, text_y("font_s", LAY["lk_text_y"] + i * 19), W, "C", "font_s", t, 0, C_GRAY,
             C_BLACK)
    cy = LAY["lk_code_cy"]
    rrect(W // 2 - 100, cy - 34, 200, 68, 224, C_TILE, C_BLACK)
    text(W // 2 - 96, text_y("font_l", cy), 192, "C", "font_l", code, 2, C_WHITE, C_TILE)
    text(0, text_y("font_m", LAY["lk_status_cy"]), W, "C", "font_m", status, 0, status_c,
         C_BLACK)
    bx, by = W // 2 - 80, LAY["lk_btn_y"]
    rrect(bx, by, 160, 44, 192, C_TILE, C_BLACK)
    text(bx, text_y("font_m", by + 22), 160, "C", "font_m", button, 0, button_c, C_TILE)
    text(0, text_y("font_s", LAY["lk_note_cy"]), W, "C", "font_s",
         "Open for 2 minutes. Your computer never pairs.", 0, C_GRAY3, C_BLACK)


def show(left=False, warn=False, label=None):
    """Set what the home screen shows: strip side and pill."""
    global LEFT, WARN, UI_STRIP_X, STRIP_X, mode
    LEFT, WARN, mode = left, warn, label
    UI_STRIP_X = W - UI_STRIP_W if left else 0
    STRIP_X = UI_STRIP_X + (UI_STRIP_W - STRIP_W) // 2


orient(False)


def render(out, land):
    """Every screen, upright or on its side, into out; returns the overview shots."""
    global ORIENT
    orient(land)
    ORIENT = 1 if land else 0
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
    dial_page(0, 60)
    save("dial")
    pads.append(shots.pop())
    for n, (name, *_) in enumerate(DL_MODES[1:], 1):
        dial_page(n, (180, 300, 700)[n - 1])
        save("dial_" + name.lower())
        shots.pop()
    gamepad()
    save("game_pad")
    pads.append(shots.pop())
    gamepad("left")
    save("game_pad_left")
    shots.pop()
    gamepad("A")
    save("game_pad_a")
    shots.pop()
    edits = []
    for name, fn in (("edit_button", lambda: editor(0)), ("edit_icon", lambda: editor(1)),
                     ("edit_colour", lambda: editor(2)), ("edit_label", lambda: editor(3)),
                     ("key_combo", lambda: key_combo()), ("app_or_link", lambda: app_or_link()),
                     ("edit_from_pc", lambda: edit_from_pc())):
        fn()
        save(name)
        edits.append(shots.pop())
    shots.append(pads[0])
    return shots, pads, edits


def sheet(path, imgs, cols):
    """The shots in a grid, cols across."""
    gap = 24
    w, h = imgs[0].size
    rows = (len(imgs) + cols - 1) // cols
    out_img = Image.new("RGB", (cols * (w + gap) - gap, rows * (h + gap) - gap), (255, 255, 255))
    for i, shot in enumerate(imgs):
        out_img.paste(shot, (i % cols * (w + gap), i // cols * (h + gap)))
    out_img.save(path)
    print(path)


def main():
    out = ROOT / "docs" / "screens"
    shots, pads, edits = render(out, False)
    sheet(out / "overview.png", shots, len(shots))
    sheet(out / "shortcut_pad.png", pads, len(pads))
    sheet(out / "editor.png", edits, len(edits))
    shots, pads, edits = render(out / "landscape", True)
    sheet(out / "overview_landscape.png", shots + pads[1:], 3)
    sheet(out / "editor_landscape.png", edits, 3)
    orient(False)


if __name__ == "__main__":
    main()
