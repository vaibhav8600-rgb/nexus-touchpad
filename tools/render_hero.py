"""Product hero images of the NEXUS Touchpad, from the case STL and the screens.

    python tools/render_hero.py hardware/case/nexus_touchpad_case_v11_4.stl [finish ...]

Renders the printed case (v11.4, or v7.4.1: their glass, outline and
end-wall openings are the same; v11.4 is modelled centred and turned, and is
turned back here)
with its cover glass showing the real screens from docs/screens (run
tools/render_screens.py first) and the parts that show through the end
wall (the nice!nano's USB-C, the reset plunger, the power switch lever), in
two finishes, and lays them out as hero images in docs/hero/<finish>/.
A small numpy rasteriser (no 3D package needed): smooth-shaded case,
glossy glass with the screen glowing under it, soft shadow, on the NEXUS
Remote wallpaper. Needs numpy, trimesh, Pillow.
"""
import math
import sys
from pathlib import Path

import numpy as np
import trimesh
from PIL import Image, ImageDraw, ImageFilter, ImageFont

ROOT = Path(__file__).resolve().parent.parent
SCREENS = ROOT / "docs" / "screens"
OUT = ROOT / "docs" / "hero"
SS = 2  # supersampling

# Case geometry, from nexus_touchpad_case_v7_4_1.py (mm).
GL_X0, GL_X1, GL_Y0, GL_Y1, GL_R = -1.81, 90.64, -2.93, 58.08, 6.0
H = 21.3
XC, YC = (GL_X0 + GL_X1) / 2, (GL_Y0 + GL_Y1) / 2
GU, GV = (GL_Y1 - GL_Y0) / 2, (GL_X1 - GL_X0) / 2   # glass half sizes, across / along
AU, AV = 48.96 / 2, 73.44 / 2                        # active area: 320 x 480 at 0.153 mm

OU, OV, OR = 32.355, 48.075, 7.85      # the case outline: half sizes, corner radius

# Case finishes, linear RGB: base colour, specular strength.
FINISHES = {
    "graphite": (np.array([0.085, 0.088, 0.095]), 0.10),
    "black": (np.array([0.011, 0.011, 0.012]), 0.16),
}

# Materials of the parts seen through the end wall: base, specular, shininess,
# environment reflection. 0 is the case itself (its finish).
METAL, PLASTIC, PCB, VOID = 1, 2, 3, 4
MATS = {
    METAL: (np.array([0.30, 0.31, 0.33]), 0.9, 60, 0.4),     # USB-C shell, switch frame
    PLASTIC: (np.array([0.018, 0.018, 0.02]), 0.35, 50, 0.05),  # plunger, lever, tongue
    PCB: (np.array([0.012, 0.012, 0.016]), 0.15, 30, 0.0),    # the nice!nano
    VOID: (np.array([0.003, 0.003, 0.003]), 0.0, 10, 0.0),    # inside the receptacle
}


def srgb_to_lin(c):
    return np.where(c <= 0.04045, c / 12.92, ((c + 0.055) / 1.055) ** 2.4)


def lin_to_srgb(c):
    c = np.clip(c, 0, 1)
    return np.where(c <= 0.0031308, c * 12.92, 1.055 * c ** (1 / 2.4) - 0.055)


def norm(v):
    return v / np.maximum(np.linalg.norm(v, axis=-1, keepdims=True), 1e-12)


def _box(x0, x1, y0, y1, z0, z1):
    m = trimesh.creation.box(extents=(x1 - x0, y1 - y0, z1 - z0))
    m.apply_translation(((x0 + x1) / 2, (y0 + y1) / 2, (z0 + z1) / 2))
    return m


def _rod(x0, x1, y, z, r):
    """A cylinder along x."""
    m = trimesh.creation.cylinder(radius=r, height=x1 - x0, sections=48)
    m.apply_transform(trimesh.transformations.rotation_matrix(math.pi / 2, (0, 1, 0)))
    m.apply_translation(((x0 + x1) / 2, y, z))
    return m


def _stadium(w, h, n=16):
    """A w x h stadium outline, (y, z) around 0, counter-clockwise."""
    r, c = h / 2, w / 2 - h / 2
    a = np.linspace(-math.pi / 2, math.pi / 2, n)
    return np.r_[np.c_[c + r * np.cos(a), r * np.sin(a)],
                 np.c_[-c - r * np.cos(a), -r * np.sin(a)]]


def _usb_c(xf, depth, y, z):
    """A USB-C receptacle, mouth at x = xf facing +x: the shell (a 0.3 mm
    stadium tube), the dark inside, the tongue."""
    o, i = _stadium(8.94, 3.26), _stadium(8.34, 2.66)
    n, xb = len(o), xf - depth

    def ring(loop, x):
        return np.c_[np.full(n, x), y + loop[:, 0], z + loop[:, 1]]

    verts = np.vstack([ring(o, xf), ring(i, xf), ring(o, xb), ring(i, xb)])
    faces = []
    for k in range(n):
        k2 = (k + 1) % n
        faces += [(k, k2, n + k2), (k, n + k2, n + k),                          # mouth
                  (k, 2 * n + k, 2 * n + k2), (k, 2 * n + k2, k2),              # outside
                  (n + k, n + k2, 3 * n + k2), (n + k, 3 * n + k2, 3 * n + k)]  # inside
    shell = trimesh.Trimesh(verts, faces, process=False)
    back = trimesh.Trimesh(np.vstack([[xb + 0.05, y, z], ring(i, xb + 0.05)]),
                           [(0, 1 + k, 1 + (k + 1) % n) for k in range(n)], process=False)
    tongue = _box(xb, xf - 0.6, y - 3.3, y + 3.3, z - 0.35, z + 0.35)
    return [(shell, METAL), (back, VOID), (tongue, PLASTIC)]


def end_wall_parts():
    """What shows through the x-max end wall, in case coordinates, from
    nexus_touchpad_case_v7_4_1.py: the nice!nano (board on its 1 mm rib,
    USB-C mouth just inside the opening), the 6x6x8 reset plunger (tip
    0.6 mm in), the slide switch (lever tip 0.4 mm in, switched on)."""
    nano_x1, nano_y = 89.29, 27.58
    return _usb_c(89.95, 7.35, nano_y, 4.8) + [
        (_box(nano_x1 - 33.3, nano_x1, nano_y - 9, nano_y + 9, 2.2, 3.2), PCB),
        (_rod(83.9, 91.89, 44.5, 4.2, 1.75), PLASTIC),
        (_box(88.09, 92.09, 6.6, 9.4, 2.45, 3.95), PLASTIC),
        (_box(83.59, 88.09, 4.0, 14.0, 1.2, 5.2), METAL),
    ]


def case_mesh(path):
    """The case in v7.4.1's frame (x along, USB-C end at x max). v11.4 is
    modelled centred, long side along y, USB-C end at y max: same shell,
    glass and openings, so a quarter turn puts it where the parts are."""
    m = trimesh.load(path)
    if np.allclose(m.bounds[:, :2].mean(axis=0), 0, atol=1.0):
        v = m.vertices.copy()
        m = trimesh.Trimesh(np.c_[XC + v[:, 1], YC - v[:, 0], v[:, 2]], m.faces, process=False)
    return m


def load_case(path):
    """The case and the parts in the device frame: u right, v up the screen
    (USB-C at the bottom), n out of the glass; glass centre at 0, glass top
    at n = 0. Per-corner normals smoothed across edges under 30 degrees,
    and a material per face (0: the case)."""
    parts = [(case_mesh(path), 0)] + end_wall_parts()
    vs, fs, mats, base = [], [], [], 0
    for m, mat in parts:
        vs.append(m.vertices)
        fs.append(m.faces + base)
        mats.append(np.full(len(m.faces), mat))
        base += len(m.vertices)
    v = np.vstack(vs)
    verts = np.c_[v[:, 1] - YC, -(v[:, 0] - XC), v[:, 2] - H]
    m = trimesh.Trimesh(verts, np.vstack(fs), process=False)
    fn, area = m.face_normals, m.area_faces
    vf = m.vertex_faces                         # (V, deg), -1 padded
    corners = m.faces.reshape(-1)               # (F*3,)
    own = np.repeat(np.arange(len(m.faces)), 3)
    nb = vf[corners]                            # (F*3, deg)
    valid = nb >= 0
    nbn = fn[np.where(valid, nb, 0)]
    close = (np.einsum("ijk,ik->ij", nbn, fn[own]) > math.cos(math.radians(30))) & valid
    w = close * area[np.where(valid, nb, 0)]
    cn = norm(np.einsum("ij,ijk->ik", w, nbn))
    return m.vertices[m.faces], cn.reshape(-1, 3, 3), fn, np.concatenate(mats)


def rr_sdf(x, y, hx, hy, r):
    """Signed distance to a rounded rectangle centred at 0: < 0 inside."""
    qx, qy = np.abs(x) - (hx - r), np.abs(y) - (hy - r)
    return (np.hypot(np.maximum(qx, 0), np.maximum(qy, 0)) + np.minimum(np.maximum(qx, qy), 0)
            - r)


class Camera:
    def __init__(self, az, el, dist=300.0, target=(0, 0, -H / 2)):
        """az: degrees around the glass normal, 0 = from the device's bottom
        (USB) end; el: degrees above the glass plane."""
        a, e = math.radians(az), math.radians(el)
        self.target = np.array(target, float)
        d = np.array([math.sin(a) * math.cos(e), -math.cos(a) * math.cos(e), math.sin(e)])
        self.pos = self.target + dist * d
        f = norm(self.target - self.pos)
        up = np.array([0, 1.0, 0]) if el > 80 else np.array([0, 0, 1.0])
        r = norm(np.cross(f, up))
        u = np.cross(r, f)
        self.R = np.stack([r, -u, f])           # world -> camera: x right, y down, z ahead

    def to_cam(self, p):
        return (p - self.pos) @ self.R.T


def render(case, cam, screen, size, finish):
    """The device filling a size (w, h) box: linear RGB and coverage, at SS."""
    tri, cn, fn, fmat = case
    W, Hh = size[0] * SS, size[1] * SS
    tc = cam.to_cam(tri.reshape(-1, 3)).reshape(-1, 3, 3)
    ncam = cn @ cam.R.T
    # fit: project at focal 1, scale the box to the frame with a margin
    pr = tc[..., :2] / tc[..., 2:3]
    lo, hi = pr.reshape(-1, 2).min(0), pr.reshape(-1, 2).max(0)
    focal = 0.94 * min(W / (hi[0] - lo[0]), Hh / (hi[1] - lo[1]))
    off = np.array([W, Hh]) / 2 - focal * (lo + hi) / 2
    p2 = pr * focal + off

    # the case is closed: cull its back faces; parts are drawn two-sided
    front = (np.einsum("ij,ij->i", fn @ cam.R.T, tc.mean(1)) < 0) | (fmat > 0)
    depth = np.full((Hh, W), np.inf, np.float32)
    nbuf = np.zeros((Hh, W, 3), np.float32)
    pbuf = np.zeros((Hh, W, 3), np.float32)
    mbuf = np.zeros((Hh, W), np.int8)
    for k in np.nonzero(front)[0]:
        (x0, y0), (x1, y1), (x2, y2) = p2[k]
        xa, xb = max(int(min(x0, x1, x2)), 0), min(int(max(x0, x1, x2)) + 1, W - 1)
        ya, yb = max(int(min(y0, y1, y2)), 0), min(int(max(y0, y1, y2)) + 1, Hh - 1)
        if xa > xb or ya > yb:
            continue
        den = (y1 - y2) * (x0 - x2) + (x2 - x1) * (y0 - y2)
        if abs(den) < 1e-9:
            continue
        X, Y = np.meshgrid(np.arange(xa, xb + 1) + 0.5, np.arange(ya, yb + 1) + 0.5)
        b0 = ((y1 - y2) * (X - x2) + (x2 - x1) * (Y - y2)) / den
        b1 = ((y2 - y0) * (X - x2) + (x0 - x2) * (Y - y2)) / den
        b2 = 1 - b0 - b1
        ins = (b0 >= 0) & (b1 >= 0) & (b2 >= 0)
        if not ins.any():
            continue
        z = tc[k, :, 2]
        iz = b0 / z[0] + b1 / z[1] + b2 / z[2]
        zz = 1 / np.where(ins, iz, 1)
        reg = depth[ya:yb + 1, xa:xb + 1]
        upd = ins & (zz < reg)
        if not upd.any():
            continue
        w = np.stack([b0 / z[0], b1 / z[1], b2 / z[2]], -1)[upd] * zz[upd, None]
        reg[upd] = zz[upd]
        nbuf[ya:yb + 1, xa:xb + 1][upd] = w @ ncam[k]
        pbuf[ya:yb + 1, xa:xb + 1][upd] = w @ tc[k]
        mbuf[ya:yb + 1, xa:xb + 1][upd] = fmat[k]

    hit = np.isfinite(depth)
    col = np.zeros((Hh, W, 3), np.float32)
    n = norm(nbuf[hit])
    v = -norm(pbuf[hit])
    mat = mbuf[hit]
    part = mat > 0
    n[part] *= np.where(np.einsum("ij,ij->i", n[part], v[part]) < 0, -1, 1)[:, None]
    case_base, case_spec = FINISHES[finish]
    base = np.tile(case_base, (len(n), 1))
    ks, shin, kenv = np.full(len(n), case_spec), np.full(len(n), 24.0), np.zeros(len(n))
    for k, (b, sp, sh, ev) in MATS.items():
        sel = mat == k
        base[sel], ks[sel], shin[sel], kenv[sel] = b, sp, sh, ev
    lights = [  # direction to the light (camera space), colour
        (norm(np.array([-0.55, -0.75, -0.45])), np.array([2.1, 2.0, 1.9])),   # key, top left
        (norm(np.array([0.85, -0.1, -0.5])), np.array([0.35, 0.40, 0.55])),    # fill, right, cool
        (norm(np.array([0.2, -0.7, 0.7])), np.array([1.4, 1.5, 1.8])),         # rim, behind
    ]
    c = base * 0.10
    for ldir, lc in lights:
        nd = np.clip(n @ ldir, 0, None)[:, None]
        spec = np.clip(np.einsum("ij,ij->i", n, norm(ldir + v)), 0, None)
        c = c + base * nd * lc + (ks * spec ** shin)[:, None] * lc * (nd > 0)
    ndv = np.einsum("ij,ij->i", n, v)
    fres = (1 - np.clip(ndv, 0, 1)) ** 4
    c = c + 0.10 * fres[:, None] * np.array([0.7, 0.8, 1.0])
    refl = 2 * ndv[:, None] * n - v                     # metal: a sky above, dark below
    c = c + (kenv * (0.03 + 0.5 * np.clip(-refl[:, 1], 0, 1) ** 2))[:, None] * base * 2
    # No ray-traced shadows: darken what lies inside the walls instead (the
    # cavity, the backs of the openings), by how far in it is. The parts
    # sit in the openings, so only their far insides darken.
    pw = pbuf[hit] @ cam.R + cam.pos
    inset = -rr_sdf(pw[:, 0], pw[:, 1], OU, OV, OR)
    occl = np.where(part, 0.8 * np.clip((inset - 3.0) / 2.0, 0, 1),
                    0.9 * np.clip((inset - 0.5) / 1.2, 0, 1)
                    * (pw[:, 2] < -1.3) * (pw[:, 2] > -20.5))
    col[hit] = c * (1 - occl)[:, None]

    # The cover glass: a rounded rectangle flush with the rim at n = 0.
    ys, xs = np.mgrid[0:Hh, 0:W]
    d = np.stack([(xs + 0.5 - off[0]) / focal, (ys + 0.5 - off[1]) / focal,
                  np.ones((Hh, W))], -1)
    ng = cam.R @ np.array([0, 0, 1.0])
    o = cam.to_cam(np.zeros(3))
    t = (o @ ng) / (d @ ng)
    pw = (d * t[..., None]) @ cam.R + cam.pos       # back to the device frame
    u, vv = pw[..., 0], pw[..., 1]
    inside = rr_sdf(u, vv, GU, GV, GL_R) <= 0
    glass = inside & (t > 0) & (t < depth)
    scr = np.zeros((Hh, W, 3), np.float32)
    act = glass & (np.abs(u) < AU) & (np.abs(vv) < AV)
    sx = (u[act] + AU) / (2 * AU) * (screen.shape[1] - 1)
    sy = (AV - vv[act]) / (2 * AV) * (screen.shape[0] - 1)
    x0, y0 = np.floor(sx).astype(int), np.floor(sy).astype(int)
    x1, y1 = np.minimum(x0 + 1, screen.shape[1] - 1), np.minimum(y0 + 1, screen.shape[0] - 1)
    fx, fy = (sx - x0)[:, None], (sy - y0)[:, None]
    scr[act] = ((screen[y0, x0] * (1 - fx) + screen[y0, x1] * fx) * (1 - fy)
                + (screen[y1, x0] * (1 - fx) + screen[y1, x1] * fx) * fy)
    dn = norm(d[glass])
    cosv = np.clip(-(dn @ ng), 0, 1)
    fr = 0.04 + 0.96 * (1 - cosv) ** 5
    refl = dn - 2 * (dn @ ng)[:, None] * ng
    sky = 0.01 + 0.10 * np.clip(-refl[:, 1], 0, 1) ** 3          # brighter looking up
    box = np.exp(-((refl[:, 0] + 0.35) ** 2 / 0.01 + (refl[:, 1] + 0.75) ** 2 / 0.015))
    env = (sky + 0.5 * box)[:, None] * np.array([0.9, 0.95, 1.0])
    col[glass] = scr[glass] * 1.1 + 0.0015 + (fr[:, None] + 0.004) * env
    cover = (hit | glass).astype(np.float32)
    return col, cover


def screen_tex(name):
    img = Image.open(SCREENS / f"{name}.png").convert("RGB")
    img = img.resize((img.width * 3, img.height * 3), Image.LANCZOS)
    return srgb_to_lin(np.asarray(img, np.float32) / 255)


def wallpaper(w, h, glows=True):
    """The NEXUS Remote night: indigo gradient, magenta and cyan glows."""
    y = np.linspace(0, 1, h)[:, None, None]
    c = (np.array([11, 11, 30]) * (1 - y) + np.array([5, 5, 12]) * y) / 255 * np.ones((h, w, 3))
    if glows:
        yy, xx = np.mgrid[0:h, 0:w]
        for gx, gy, rx, ry, rgb, a in ((0.88, 0.08, 0.55, 0.55, (214, 51, 255), 0.30),
                                       (0.06, 0.95, 0.60, 0.50, (0, 224, 255), 0.22),
                                       (0.45, 0.50, 0.70, 0.70, (92, 255, 192), 0.05)):
            dd = ((xx / w - gx) / rx) ** 2 + ((yy / h - gy) / ry) ** 2
            k = (a * np.clip(1 - np.sqrt(dd), 0, 1) ** 1.6)[..., None]
            c = c * (1 - k) + np.array(rgb) / 255 * k
    return Image.fromarray((np.clip(c, 0, 1) * 255).astype(np.uint8))


def device(case, cam, screen, size, finish):
    """RGBA of the device at size."""
    col, cover = render(case, cam, screen_tex(screen), size, finish)
    rgb = Image.fromarray((lin_to_srgb(col) * 255).astype(np.uint8))
    a = Image.fromarray((cover * 255).astype(np.uint8))
    out = rgb.convert("RGBA")
    out.putalpha(a)
    return out.resize(size, Image.LANCZOS)


def place(bg, dev, xy, shadow=True):
    """dev onto bg at xy, a soft shadow under it."""
    if shadow:
        a = dev.getchannel("A")
        sh = Image.new("L", bg.size, 0)
        sh.paste(a, (xy[0] + dev.width // 40, xy[1] + dev.height // 18))
        sh = sh.filter(ImageFilter.GaussianBlur(dev.width / 22)).point(lambda p: p * 0.75)
        bg.paste(Image.new("RGB", bg.size, (0, 0, 0)), (0, 0), sh)
    bg.paste(dev, xy, dev)


def font(name, size):
    for f in (name, "segoeui.ttf"):
        try:
            return ImageFont.truetype(f, size)
        except OSError:
            continue
    return ImageFont.load_default(size=size)


def tracked(draw, xy, s, f, fill, track, anchor_center=False):
    w = sum(draw.textlength(ch, font=f) for ch in s) + track * (len(s) - 1)
    x = xy[0] - w / 2 if anchor_center else xy[0]
    for ch in s:
        draw.text((x, xy[1]), ch, font=f, fill=fill)
        x += draw.textlength(ch, font=f) + track


MINT, WHITE, GREY = (92, 255, 192), (255, 255, 255), (160, 164, 184)


def hero_main(case, finish):
    W, Hh = 2400, 1350
    bg = wallpaper(W, Hh)
    dev = device(case, Camera(-24, 40), "home", (1000, 1150), finish)
    place(bg, dev, (1260, 110))
    d = ImageDraw.Draw(bg)
    tracked(d, (150, 330), "NEXUS", font("segoeuib.ttf", 40), MINT, 14)
    d.text((146, 390), "Touchpad", font=font("segoeuib.ttf", 150), fill=WHITE)
    body = font("segoeuil.ttf", 46)
    for i, line in enumerate(["A 3.5-inch glass trackpad that clips",
                              "onto the Sofle, with a screen of its own."]):
        d.text((152, 600 + i * 62), line, font=body, fill=(220, 222, 235))
    small = font("segoeui.ttf", 34)
    for i, line in enumerate(["Multi-touch gestures, natural scrolling, pinch to zoom",
                              "A shortcut pad, a jog dial and a game pad",
                              "Bluetooth, USB-C or the NEXUS dongle; clips onto rails"]):
        d.ellipse((152, 772 + i * 58, 164, 784 + i * 58), fill=MINT)
        d.text((184, 754 + i * 58), line, font=small, fill=GREY)
    tracked(d, (152, 1180), "VAIBHAV TECH", font("segoeuib.ttf", 28), (120, 124, 150), 10)
    return bg


def lineup(case, finish, shots, title, subtitle):
    W, Hh = 2400, 1500
    bg = wallpaper(W, Hh)
    d = ImageDraw.Draw(bg)
    tracked(d, (W / 2, 90), "NEXUS TOUCHPAD", font("segoeuib.ttf", 30), MINT, 12, True)
    tf = font("segoeuib.ttf", 76)
    d.text((W / 2, 140), title, font=tf, fill=WHITE, anchor="mt")
    d.text((W / 2, 250), subtitle, font=font("segoeuil.ttf", 38), fill=GREY, anchor="mt")
    n = len(shots)
    cw = 520
    gap = (W - n * cw) // (n + 1)
    cap = font("segoeui.ttf", 34)
    for i, (screen, label) in enumerate(shots):
        x = gap + i * (cw + gap)
        dev = device(case, Camera(0, 74), screen, (cw, 940), finish)
        place(bg, dev, (x, 360))
        d.text((x + cw / 2, 1250), label, font=cap, fill=(225, 228, 240), anchor="mt")
    return bg


def detail(case, finish):
    W, Hh = 2400, 1350
    bg = wallpaper(W, Hh)
    dev = device(case, Camera(28, 20, dist=260), "control_center", (1400, 1030), finish)
    place(bg, dev, (930, 190))
    d = ImageDraw.Draw(bg)
    tracked(d, (150, 360), "NEXUS TOUCHPAD", font("segoeuib.ttf", 30), MINT, 12)
    d.text((146, 410), "Built to clip on.", font=font("segoeuib.ttf", 92), fill=WHITE)
    small = font("segoeui.ttf", 36)
    for i, line in enumerate(["USB-C, power switch and reset at one end",
                              "Drops onto two rails in either Sofle half",
                              "Glass flush with the keyboard rim, 21.3 mm",
                              "nice!nano, ZMK, a LiPo for days of use"]):
        d.ellipse((152, 584 + i * 64, 164, 596 + i * 64), fill=MINT)
        d.text((184, 566 + i * 64), line, font=small, fill=GREY)
    return bg


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    case = load_case(sys.argv[1])
    finishes = sys.argv[2:] or list(FINISHES)
    for finish in finishes:
        out = OUT / finish
        out.mkdir(parents=True, exist_ok=True)
        shots = {
            "hero": lambda: hero_main(case, finish),
            "hero_screens": lambda: lineup(
                case, finish,
                [("home", "Trackpad"), ("control_center", "Control center"),
                 ("shortcuts_everyday", "Shortcut pad"), ("settings", "Settings")],
                "Every screen, on the glass.",
                "Pull the top right corner for the control center, the top left for shortcuts."),
            "hero_shortcuts": lambda: lineup(
                case, finish,
                [("shortcuts_everyday", "Everyday"), ("shortcuts_media", "Media"),
                 ("shortcuts_apps", "Apps"), ("shortcuts_developer", "Developer")],
                "A shortcut pad, built in.",
                "Four pages of twelve keys. Swipe between them; edit one file to change them."),
            "hero_dial_pad": lambda: lineup(
                case, finish,
                [("dial", "Jog dial: scroll"), ("dial_tabs", "Jog dial: tabs"),
                 ("dial_zoom", "Jog dial: zoom"), ("game_pad", "Game pad")],
                "Turn it. Play it.",
                "A jog dial for scroll, tabs, volume and zoom, and a game pad for the dongle."),
            "hero_detail": lambda: detail(case, finish),
        }
        for name, make in shots.items():
            make().save(out / f"{name}.png")
            print(out / f"{name}.png")


if __name__ == "__main__":
    main()
