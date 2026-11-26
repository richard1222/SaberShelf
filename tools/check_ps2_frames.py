"""Validate the spinning-PS2 turntable frames: count, dimensions,
BITMAPV4 header with a real alpha mask, transparent corners and an
opaque console in the middle. Run in the WSL lane after
tools/make_ps2_frames.py. Exit 0 = all checks pass."""
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
DIR = os.path.join(HERE, "..", "local", "package", "USRDIR", "art", "ps2")

fails = []


def check(cond, msg):
    print(("ok  " if cond else "FAIL"), msg)
    if not cond:
        fails.append(msg)


files = sorted(f for f in os.listdir(DIR) if f.endswith(".bmp")) if os.path.isdir(DIR) else []
check(len(files) == 36, "36 frame files (got %d)" % len(files))
sizes = set()
for fn in files:
    p = os.path.join(DIR, fn)
    with open(p, "rb") as f:
        data = f.read()
    check(data[:2] == b"BM", "%s: BM magic" % fn)
    dib = struct.unpack("<I", data[14:18])[0]
    w, h = struct.unpack("<ii", data[18:26])
    bpp = struct.unpack("<H", data[28:30])[0]
    comp = struct.unpack("<I", data[30:34])[0]
    sizes.add((w, h))
    if fn == files[0]:
        check(dib == 124, "BITMAPV4 header (dib=%d)" % dib)
        check(bpp == 32, "32 bpp (got %d)" % bpp)
        check(comp == 3, "BI_BITFIELDS compression")
        masks = struct.unpack("<IIII", data[54:70])
        check(masks[3] == 0xFF000000, "alpha mask present %08x" % masks[3])
    off = struct.unpack("<I", data[10:14])[0]
    px = data[off:]
    # BMP rows are bottom-up: first dword = bottom-left corner
    corner = struct.unpack("<I", px[0:4])[0]
    # true center pixel: rows are bottom-up, so image row h//2 sits
    # at data row h-1-h//2 (len(px)//2 lands on column 0 - the bug
    # that made this check report a transparent "center")
    mid_off = ((h - 1 - h // 2) * w + w // 2) * 4
    mid = struct.unpack("<I", px[mid_off:mid_off + 4])[0]
    if fn == files[0]:
        check((corner >> 24) == 0, "corner pixel transparent (a=%d)" % (corner >> 24))
        check((mid >> 24) > 200, "center pixel opaque (a=%d)" % (mid >> 24))
check(sizes == {(220, 352)}, "all frames 220x352 (got %s)" % (sizes,))

print("RESULT:", "PASS" if not fails else "%d FAILURES" % len(fails))
sys.exit(1 if fails else 0)
