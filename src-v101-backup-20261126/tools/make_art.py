"""Generate SaberShelf package art: ICON0.PNG (320x176) and
PIC1.PNG (1920x1080). Wii Menu look matching the v1.01 app UI:
light gradient, white rounded channel tiles, one glowing blue,
title underneath."""
from PIL import Image, ImageDraw, ImageFont
import os

BG = (223, 230, 237)
PANEL = (255, 255, 255)
PANEL2 = (242, 245, 248)
EDGE = (167, 180, 192)
ACCENT = (61, 143, 209)
TEXT = (46, 58, 70)
DIM = (93, 109, 125)

OUT = os.path.join(os.path.dirname(__file__), "..", "local")


def font(size):
    for p in ("/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",
              "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"):
        if os.path.exists(p):
            return ImageFont.truetype(p, size)
    return ImageFont.load_default()


def draw_scene(w, h):
    img = Image.new("RGB", (w, h), BG)
    d = ImageDraw.Draw(img)
    # shelf rows of tiles
    cols, rows = 5, 3
    mx, my = w * 0.06, h * 0.10
    tw = (w - mx * 2) / cols
    th = (h * 0.62) / rows
    shades = [PANEL, PANEL2, (31, 38, 51), (20, 25, 34), (27, 33, 45)]
    for r in range(rows):
        for c in range(cols):
            x0 = mx + c * tw + tw * 0.08
            y0 = my + r * th + th * 0.10
            x1 = mx + (c + 1) * tw - tw * 0.08
            y1 = my + (r + 1) * th - th * 0.10
            fill = shades[(r * cols + c) % len(shades)]
            outline = EDGE
            width = max(1, w // 480)
            if r == 1 and c == 2:
                outline = ACCENT
                width = max(2, w // 160)
            d.rounded_rectangle([x0, y0, x1, y1], radius=th * 0.12,
                                fill=fill, outline=outline, width=width)
            # spine line like a cover's title bar
            d.rectangle([x0 + tw * 0.12, y0 + th * 0.16,
                         x1 - tw * 0.12, y0 + th * 0.30], fill=EDGE)
    # title
    f = font(int(h * 0.13))
    title = "SaberShelf"
    bbox = d.textbbox((0, 0), title, font=f)
    d.text(((w - (bbox[2] - bbox[0])) / 2, h * 0.76), title, font=f, fill=TEXT)
    f2 = font(int(h * 0.055))
    sub = "PS3 GAME LIBRARY"
    bbox = d.textbbox((0, 0), sub, font=f2)
    d.text(((w - (bbox[2] - bbox[0])) / 2, h * 0.90), sub, font=f2, fill=DIM)
    return img


icon = draw_scene(320, 176)
icon.save(os.path.join(OUT, "ICON0.PNG"))
pic = draw_scene(1920, 1080)
os.makedirs(os.path.join(OUT, "package"), exist_ok=True)
pic.save(os.path.join(OUT, "package", "PIC1.PNG"))
print("art written")
