"""Generate SaberShelf package art: ICON0.PNG (320x176) and
PIC1.PNG (1920x1080). PS2 Browser look matching the v1.02 app UI:
deep blue radial void, floating cover icons with a cyan glow on
the selected one, a slim ridged tower at the right, pale glowing
title underneath."""
import math
import os

from PIL import Image, ImageDraw, ImageFilter, ImageFont

OUT = os.path.join(os.path.dirname(__file__), "..", "local")


def font(size):
    for p in ("/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",
              "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"):
        if os.path.exists(p):
            return ImageFont.truetype(p, size)
    return ImageFont.load_default()


def void_bg(w, h):
    """Radial void: electric blue core fading to near-black blue."""
    small = Image.new("RGB", (160, 90))
    px = small.load()
    for y in range(90):
        for x in range(160):
            dx = (x - 78) / 88.0
            dy = (y - 36) / 88.0
            t = min(1.0, math.sqrt(dx * dx + dy * dy)) ** 1.25
            core = (29, 63, 126)
            edge = (2, 4, 14)
            px[x, y] = tuple(int(core[i] + (edge[i] - core[i]) * t)
                             for i in range(3))
    return small.resize((w, h), Image.BICUBIC)


def draw_scene(w, h):
    img = void_bg(w, h).convert("RGB")
    glow = Image.new("RGB", (w, h), (0, 0, 0))
    gd = ImageDraw.Draw(glow)
    d = ImageDraw.Draw(img, "RGBA")
    u = w / 1920.0  # unit scale from the PIC1 layout
    # floating cover icons (dark sleeves with a spine line), one
    # selected with the cyan aura
    covers = [(0.10, 0.16, 0.30, 0.52), (0.36, 0.13, 0.56, 0.55),
              (0.63, 0.16, 0.80, 0.52)]
    fills = [(24, 34, 58), (30, 42, 70), (22, 30, 50)]
    for i, (x0, y0, x1, y1) in enumerate(covers):
        box = [x0 * w, y0 * h, x1 * w, y1 * h]
        if i == 1:
            gd.ellipse([box[0] - 60 * u * 2, box[1] - 30 * u * 2,
                        box[2] + 60 * u * 2, box[3] + 30 * u * 2],
                       fill=(30, 80, 140))
        d.rounded_rectangle(box, radius=10 * u * 2, fill=fills[i],
                            outline=(110, 150, 200), width=max(1, int(2 * u * 2)))
        d.rectangle([box[0] + (box[2] - box[0]) * 0.14, box[1] + (box[3] - box[1]) * 0.16,
                     box[2] - (box[2] - box[0]) * 0.14, box[1] + (box[3] - box[1]) * 0.30],
                    fill=(90, 120, 170))
    # screen the blurred aura over the scene (additive light)
    import numpy as np
    aura = glow.filter(ImageFilter.GaussianBlur(24 * u * 2))
    img = Image.fromarray(
        (np.asarray(img).astype(int) +
         np.asarray(aura).astype(int)).clip(0, 255).astype("uint8"))
    d = ImageDraw.Draw(img, "RGBA")
    # the tower: slim ridged slab at the right with the badge dot
    tx0, ty0, tx1, ty1 = 0.865 * w, 0.10 * h, 0.925 * w, 0.60 * h
    d.rectangle([tx0, ty0, tx1, ty1], fill=(16, 16, 22),
                outline=(120, 160, 210), width=max(1, int(2 * u * 2)))
    gx = tx0 + (tx1 - tx0) * 0.12
    while gx < tx0 + (tx1 - tx0) * 0.55:
        d.rectangle([gx, ty0, gx + max(1, 2 * u * 2), ty1], fill=(40, 40, 54))
        gx += (tx1 - tx0) * 0.11
    d.ellipse([tx0 + (tx1 - tx0) * 0.18, ty0 + (ty1 - ty0) * 0.10,
               tx0 + (tx1 - tx0) * 0.50, ty0 + (ty1 - ty0) * 0.22],
              fill=(216, 44, 34))
    d.rectangle([tx0 + (tx1 - tx0) * 0.18, ty0 + (ty1 - ty0) * 0.24,
                 tx0 + (tx1 - tx0) * 0.52, ty0 + (ty1 - ty0) * 0.28],
                fill=(52, 96, 224))
    # glowing title
    f = font(int(h * 0.13))
    title = "SaberShelf"
    bbox = d.textbbox((0, 0), title, font=f)
    tw = bbox[2] - bbox[0]
    tx, ty = (w - tw) / 2, h * 0.68
    for ox, oy in ((-2, 0), (2, 0), (0, -2), (0, 2)):
        d.text((tx + ox, ty + oy), title, font=f, fill=(42, 74, 122))
    d.text((tx, ty + 3), title, font=f, fill=(2, 4, 12))
    d.text((tx, ty), title, font=f, fill=(235, 243, 252))
    f2 = font(int(h * 0.05))
    sub = "PS3 GAME LIBRARY"
    bbox = d.textbbox((0, 0), sub, font=f2)
    d.text(((w - (bbox[2] - bbox[0])) / 2, h * 0.86), sub, font=f2,
           fill=(143, 165, 196))
    return img


icon = draw_scene(320, 176)
icon.save(os.path.join(OUT, "ICON0.PNG"))
pic = draw_scene(1920, 1080)
os.makedirs(os.path.join(OUT, "package"), exist_ok=True)
pic.save(os.path.join(OUT, "package", "PIC1.PNG"))
print("art written")
