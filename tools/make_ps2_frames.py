"""Generate the spinning fat-PS2 turntable frames for SaberShelf.

No Blender in this lane, so this is a small software renderer: the
original fat PlayStation 2 standing vertically (ridged tower) is a
textured box model (front with grooves + tray door + PS logo badge,
grooved side, vented back, translucent blue vertical-stand discs),
orbit-rendered with a perspective camera into 36 RGBA frames.
Frames land in local/package/USRDIR/art/ps2/frame_%02d.bmp as
32-bit BITMAPV4 BMPs (explicit alpha mask, like Neon's Xbox frames)
so SDL_LoadBMP gives the app a surface with a real alpha channel.

Run in the WSL lane:  python3 tools/make_ps2_frames.py
"""
import math
import os
import struct
import sys

import numpy as np
from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
OUT_DIR = os.path.join(HERE, "..", "local", "package", "USRDIR", "art", "ps2")

FRAMES = 36
SS = 2                      # supersample factor
FW, FH = 220 * SS, 352 * SS  # render canvas (final 220x352)
CAM_D = 700.0               # camera distance (mm-ish units)
CAM_F = 660.0 * SS          # focal length: tower+stand ~590 SS px tall
ELEV = math.radians(13.0)   # camera elevation

# Tower geometry (mm): fat PS2 standing vertically.
BX, BY, BZ = 39.0, 150.5, 91.0     # half extents: 78 wide, 301 tall, 182 deep
STAND_Y0, STAND_Y1 = -162.0, -150.0


def font(size):
    for p in ("/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",
              "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"):
        if os.path.exists(p):
            return ImageFont.truetype(p, size)
    return ImageFont.load_default()


def vgrad(w, h, top, bot):
    img = Image.new("RGB", (w, h))
    px = img.load()
    for y in range(h):
        t = y / max(1, h - 1)
        c = tuple(int(top[i] + (bot[i] - top[i]) * t) for i in range(3))
        for x in range(w):
            px[x, y] = c
    return img


def tex_front():
    """Front face (78 x 301): grooved slab left, tray door right,
    PS logo badge, buttons + LEDs. Canvas 208x800, v=0 is the top."""
    img = vgrad(208, 800, (36, 36, 44), (21, 21, 27))
    d = ImageDraw.Draw(img, "RGBA")
    # groove slab (left ~58%): vertical ridges
    for gx in range(2, 118, 13):
        d.rectangle([gx, 0, gx + 4, 800], fill=(10, 10, 14))
        d.rectangle([gx + 4, 0, gx + 5, 800], fill=(72, 72, 90))
    d.rectangle([118, 0, 120, 800], fill=(80, 80, 100))
    d.rectangle([120, 0, 121, 800], fill=(6, 6, 9))
    # soft specular streak over the slab
    for i in range(46):
        a = int(26 * (1 - i / 46.0))
        d.rectangle([16 + i, 0, 17 + i, 800], fill=(255, 255, 255, a))
    # tray door (right portion)
    d.rectangle([132, 80, 200, 540], fill=(27, 27, 34), outline=(66, 66, 84), width=2)
    d.rectangle([163, 112, 167, 468], fill=(10, 10, 14))
    d.rectangle([167, 112, 168, 468], fill=(60, 60, 78))
    d.rectangle([136, 548, 196, 552], fill=(9, 9, 13))
    # eject button: ring + triangle
    d.ellipse([152, 566, 180, 594], outline=(104, 104, 128), width=3)
    d.polygon([(166, 574), (160, 586), (172, 586)], fill=(150, 150, 175))
    # power button + LEDs
    d.rounded_rectangle([138, 636, 194, 670], radius=8, fill=(38, 38, 48),
                        outline=(76, 76, 96), width=2)
    d.ellipse([148, 696, 158, 706], fill=(96, 255, 156))
    d.ellipse([172, 696, 182, 706], fill=(150, 52, 46))
    # PS logo badge on the slab, upper area: red P over a flat
    # tricolour S (yellow/green/blue), the classic badge read.
    # P stem + bowl
    d.rectangle([44, 104, 60, 196], fill=(216, 44, 34))
    d.pieslice([44, 100, 100, 158], start=-90, end=90, fill=(216, 44, 34))
    d.rectangle([44, 100, 62, 158], fill=(216, 44, 34))
    d.pieslice([58, 112, 86, 146], start=-90, end=90, fill=(36, 36, 44))
    d.rectangle([58, 112, 62, 146], fill=(36, 36, 44))
    # S lying flat: three slanted bands
    d.polygon([(36, 176), (104, 176), (94, 190), (26, 190)], fill=(246, 198, 44))
    d.polygon([(30, 192), (98, 192), (88, 206), (20, 206)], fill=(64, 192, 84))
    d.polygon([(24, 208), (92, 208), (82, 222), (14, 222)], fill=(52, 96, 224))
    # base band
    d.rectangle([0, 756, 208, 800], fill=(14, 14, 18))
    d.rectangle([0, 754, 208, 756], fill=(60, 60, 78))
    return img


def tex_side(right=True):
    """Side face (182 x 301): horizontal grooves over the upper
    part (the wrapped ridged panel), vents at the rear-bottom."""
    img = vgrad(256, 800, (31, 31, 39), (18, 18, 24))
    d = ImageDraw.Draw(img, "RGBA")
    for gy in range(28, 436, 16):
        d.rectangle([0, gy, 256, gy + 3], fill=(10, 10, 14))
        d.rectangle([0, gy + 3, 256, gy + 4], fill=(64, 64, 82))
    d.rectangle([196, 0, 198, 800], fill=(54, 54, 70))
    for i in range(60):
        a = int(18 * (1 - i / 60.0))
        d.rectangle([30 + i, 0, 31 + i, 800], fill=(255, 255, 255, a))
    if right:
        # rear vent slots (u 140..232 = rear half)
        for vx in range(140, 226, 14):
            for vy in range(648, 772, 16):
                d.rounded_rectangle([vx, vy, vx + 8, vy + 9], radius=3,
                                    fill=(7, 7, 11))
    else:
        d.rectangle([20, 380, 150, 398], fill=(34, 34, 43))
        d.rectangle([20, 380, 150, 382], fill=(62, 62, 80))
    return img


def tex_back():
    img = vgrad(208, 800, (21, 21, 27), (15, 15, 20))
    d = ImageDraw.Draw(img, "RGBA")
    for vy in range(60, 380, 20):
        for vx in range(20, 190, 20):
            d.ellipse([vx, vy, vx + 7, vy + 7], fill=(7, 7, 11))
    d.rectangle([0, 756, 208, 800], fill=(12, 12, 16))
    return img


def tex_top():
    img = vgrad(208, 256, (32, 32, 40), (25, 25, 33))
    d = ImageDraw.Draw(img, "RGBA")
    for gx in range(2, 118, 13):
        d.rectangle([gx, 0, gx + 4, 256], fill=(11, 11, 15))
        d.rectangle([gx + 4, 0, gx + 5, 256], fill=(66, 66, 84))
    d.rectangle([118, 0, 120, 256], fill=(76, 76, 98))
    return img


# ---- 3D machinery -------------------------------------------------

def rot_y(p, a):
    c, s = math.cos(a), math.sin(a)
    x, y, z = p
    return (x * c + z * s, y, -x * s + z * c)


def rot_x(p, a):
    c, s = math.cos(a), math.sin(a)
    x, y, z = p
    return (x, y * c - z * s, y * s + z * c)


def project(p):
    """View: camera at +z looking to origin, after elevation tilt."""
    x, y, z = rot_x(p, ELEV)
    denom = CAM_D - z
    return (FW / 2 + CAM_F * x / denom, FH / 2 - CAM_F * y / denom, denom)


def find_coeffs(target, source):
    """Coefficients mapping target (output) coords to source coords
    for PIL's PERSPECTIVE transform."""
    matrix = []
    for (x1, y1), (x2, y2) in zip(source, target):
        matrix.append([x1, y1, 1, 0, 0, 0, -x2 * x1, -x2 * y1])
        matrix.append([0, 0, 0, x1, y1, 1, -y2 * x1, -y2 * y1])
    a = np.matrix(matrix, dtype=float)
    b = np.array(target).reshape(8)
    res = np.linalg.solve(a, b)
    return np.array(res).reshape(8)


class Face:
    def __init__(self, corners, tex=None, color=None, alpha=255):
        self.corners = corners      # 3D, order TL TR BR BL seen from outside
        self.tex = tex              # PIL RGB image or None
        self.color = color          # flat RGB when tex is None
        self.alpha = alpha

    def normal(self):
        # corners are TL TR BR BL seen from outside; the outward
        # normal is (BL-TL) x (TR-TL) for that winding.
        (x0, y0, z0), (x1, y1, z1) = self.corners[0], self.corners[1]
        (x3, y3, z3) = self.corners[3]
        ux, uy, uz = x1 - x0, y1 - y0, z1 - z0
        vx, vy, vz = x3 - x0, y3 - y0, z3 - z0
        nx, ny, nz = vy * uz - vz * uy, vz * ux - vx * uz, vx * uy - vy * ux
        ln = math.sqrt(nx * nx + ny * ny + nz * nz) or 1.0
        return (nx / ln, ny / ln, nz / ln)


def build_model(textures):
    f_tex, r_tex, l_tex, b_tex, t_tex = textures
    F = [
        # front (+z): TL TR BR BL with +x to the viewer's right
        Face([(-BX, BY, BZ), (BX, BY, BZ), (BX, -BY, BZ), (-BX, -BY, BZ)], tex=f_tex),
        # right (+x): u runs front(+z) -> back(-z)
        Face([(BX, BY, BZ), (BX, BY, -BZ), (BX, -BY, -BZ), (BX, -BY, BZ)], tex=r_tex),
        # left (-x): u runs back(-z) -> front(+z)
        Face([(-BX, BY, -BZ), (-BX, BY, BZ), (-BX, -BY, BZ), (-BX, -BY, -BZ)], tex=l_tex),
        # back (-z)
        Face([(BX, BY, -BZ), (-BX, BY, -BZ), (-BX, -BY, -BZ), (BX, -BY, -BZ)], tex=b_tex),
        # top (+y): v runs back(-z) -> front(+z)
        Face([(-BX, BY, -BZ), (BX, BY, -BZ), (BX, BY, BZ), (-BX, BY, BZ)], tex=t_tex),
        # bottom (rarely visible; flat dark)
        Face([(-BX, -BY, BZ), (BX, -BY, BZ), (BX, -BY, -BZ), (-BX, -BY, -BZ)],
             color=(10, 10, 13)),
    ]
    # vertical stand: two stacked translucent discs (20-gon prisms)
    for (rad, y0, y1, col, al) in (
            (104.0, STAND_Y0, STAND_Y0 + 6, (52, 110, 190), 135),
            (94.0, STAND_Y0 + 6, STAND_Y1, (96, 164, 240), 170)):
        n = 20
        ring0 = [(rad * math.cos(2 * math.pi * i / n), y0,
                  rad * math.sin(2 * math.pi * i / n)) for i in range(n)]
        ring1 = [(rad * math.cos(2 * math.pi * i / n), y1,
                  rad * math.sin(2 * math.pi * i / n)) for i in range(n)]
        for i in range(n):
            j = (i + 1) % n
            F.append(Face([ring1[i], ring1[j], ring0[j], ring0[i]],
                          color=col, alpha=al))
            # top disc as a triangle fan (degenerate quads)
            F.append(Face([(0.0, y1, 0.0), ring1[j], ring1[i], ring1[i]],
                          color=col, alpha=min(255, al + 30)))
    return F


def shade(img, factor):
    arr = np.asarray(img).astype(np.float32)
    arr[..., :3] = np.clip(arr[..., :3] * factor, 0, 255)
    return Image.fromarray(arr.astype(np.uint8), img.mode)


def render_frame(faces, azim):
    canvas = Image.new("RGBA", (FW, FH), (0, 0, 0, 0))
    # ground shadow + stand glow, centered under the tower
    gx, gy, _ = project((0, STAND_Y0, 0))
    glow = Image.new("RGBA", (FW, FH), (0, 0, 0, 0))
    gd = ImageDraw.Draw(glow)
    rw = int(120 * SS)
    gd.ellipse([gx - rw, gy - rw // 6, gx + rw, gy + rw // 6], fill=(64, 140, 255, 90))
    glow = glow.filter(ImageFilter.GaussianBlur(18 * SS))
    sh = Image.new("RGBA", (FW, FH), (0, 0, 0, 0))
    sd = ImageDraw.Draw(sh)
    sw = int(100 * SS)
    sd.ellipse([gx - sw, gy - sw // 7, gx + sw, gy + sw // 7], fill=(0, 0, 8, 150))
    sh = sh.filter(ImageFilter.GaussianBlur(10 * SS))
    # Fade both light layers to zero before every canvas border:
    # the first frames let the oversized glow reach the edges, and
    # the clipped ellipse showed up in-app as a faint rectangle.
    win = Image.new("L", (FW, FH), 0)
    ImageDraw.Draw(win).rectangle([70, 70, FW - 70, FH - 10], fill=255)
    win = win.filter(ImageFilter.GaussianBlur(30 * SS))
    for layer in (glow, sh):
        layer.putalpha(ImageChops.multiply(layer.getchannel("A"), win))
    canvas.alpha_composite(glow)
    canvas.alpha_composite(sh)

    light = (-0.45, 0.75, 0.55)
    ll = math.sqrt(sum(v * v for v in light))
    light = tuple(v / ll for v in light)

    draw = []
    for face in faces:
        rc = [rot_y(c, azim) for c in face.corners]
        n = face.normal()
        n_world = rot_y(n, azim)            # for world-fixed lighting
        n_view = rot_x(n_world, ELEV)       # for camera visibility
        cx = sum(c[0] for c in rc) / len(rc)
        cy = sum(c[1] for c in rc) / len(rc)
        cz = sum(c[2] for c in rc) / len(rc)
        # camera sits at +z in view space; a face shows when its
        # view-space normal points back toward the camera (+z)
        if face.tex is not None and n_view[2] <= 0.015:
            continue
        if face.tex is None and face.alpha >= 255 and n_view[2] <= -0.4:
            continue
        depth = CAM_D - rot_x((cx, cy, cz), ELEV)[2]
        draw.append((depth, face, rc, n_world))
    draw.sort(key=lambda t: -t[0])

    for depth, face, rc, nr in draw:
        pts = [project(c) for c in rc]
        quad = [(p[0], p[1]) for p in pts]
        bright = 0.52 + 0.55 * max(0.0, sum(nr[i] * light[i] for i in range(3)))
        if face.tex is not None:
            tex = face.tex.convert("RGBA")
            tw, th = tex.size
            # PIL's PERSPECTIVE coeffs map output -> input, so the
            # texture corners are the "target" and the screen quad
            # the "source" here (the original call had them swapped
            # and warped every face into a sliver at the origin).
            coeffs = find_coeffs([(0, 0), (tw, 0), (tw, th), (0, th)], quad)
            warped = tex.transform((FW, FH), Image.PERSPECTIVE, coeffs,
                                   Image.BICUBIC)
            warped = shade(warped, bright)
            mask = Image.new("L", (FW, FH), 0)
            ImageDraw.Draw(mask).polygon(quad, fill=255)
            canvas.paste(warped, (0, 0), mask)
            # faint cool rim along the silhouette edges: defines the
            # black tower against the dark void
            rim = Image.new("RGBA", (FW, FH), (0, 0, 0, 0))
            ImageDraw.Draw(rim).polygon(quad, outline=(150, 190, 235, 80),
                                        width=SS)
            canvas.alpha_composite(rim)
        else:
            col = tuple(int(min(255, c * (0.5 + 0.5 * bright))) for c in face.color)
            layer = Image.new("RGBA", (FW, FH), (0, 0, 0, 0))
            ImageDraw.Draw(layer).polygon(quad, fill=col + (face.alpha,))
            canvas.alpha_composite(layer)
    return canvas


def save_bmp_v4(img, path):
    """Save RGBA as a 32-bit BITMAPV4 BMP with explicit masks so
    SDL_LoadBMP surfaces carry a real alpha channel."""
    img = img.transpose(Image.FLIP_TOP_BOTTOM)  # BMP rows are bottom-up
    w, h = img.size
    px = img.tobytes()  # RGBA rows, top-down after flip = bottom-up
    # convert RGBA -> BGRA byte order (dword AARRGGBB)
    arr = np.frombuffer(px, dtype=np.uint8).reshape(-1, 4)
    bgra = np.empty_like(arr)
    bgra[:, 0] = arr[:, 2]
    bgra[:, 1] = arr[:, 1]
    bgra[:, 2] = arr[:, 0]
    bgra[:, 3] = arr[:, 3]
    data = bgra.tobytes()
    header_size = 124
    offset = 14 + header_size
    file_size = offset + len(data)
    out = bytearray()
    out += b"BM" + struct.pack("<IHHI", file_size, 0, 0, offset)
    out += struct.pack("<IiiHH", header_size, w, h, 1, 32)
    out += struct.pack("<I", 3)                      # BI_BITFIELDS
    out += struct.pack("<I", len(data))
    out += struct.pack("<ii", 2835, 2835)
    out += struct.pack("<II", 0, 0)
    out += struct.pack("<IIII", 0x00FF0000, 0x0000FF00, 0x000000FF, 0xFF000000)
    out += struct.pack("<I", 0x73524742)              # 'sRGB'
    out += bytes(64)                                  # endpoints + gamma
    out += data
    with open(path, "wb") as f:
        f.write(out)


def main():
    os.makedirs(OUT_DIR, exist_ok=True)
    textures = (tex_front(), tex_side(True), tex_side(False), tex_back(), tex_top())
    faces = build_model(textures)
    for i in range(FRAMES):
        azim = 2 * math.pi * i / FRAMES + math.radians(28)
        frame = render_frame(faces, azim)
        frame = frame.resize((220, 352), Image.LANCZOS)
        # alpha cleanup: blurred rim/glow leaves 1-2/255 alpha dust
        # across the empty corners; zero it so "transparent" is exact
        arr = np.asarray(frame).copy()
        arr[..., 3] = np.where(arr[..., 3] < 8, 0, arr[..., 3])
        frame = Image.fromarray(arr, "RGBA")
        save_bmp_v4(frame, os.path.join(OUT_DIR, "frame_%02d.bmp" % i))
        print("frame", i)
    # contact sheet for visual QA
    sheet = Image.new("RGBA", (220 * 4, 352 * 2), (10, 14, 30, 255))
    for k, idx in enumerate((0, 5, 9, 14, 18, 23, 27, 32)):
        fr = Image.open(os.path.join(OUT_DIR, "frame_%02d.bmp" % idx))
        sheet.alpha_composite(fr, ((k % 4) * 220, (k // 4) * 352))
    sheet.convert("RGB").save(os.path.join(HERE, "..", "ps2_contact.png"))
    print("done ->", os.path.normpath(OUT_DIR))


if __name__ == "__main__":
    main()
