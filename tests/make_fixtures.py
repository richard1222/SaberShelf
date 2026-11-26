"""Build a fixture tree mirroring Rich's real console layout (same
folder/file names as the 2026-11-26 FTP recon) for host tests.

PARAM.SFO files are written here from the documented format
(little-endian tables, 0x0204 string entries) - independently of
the C parser, so the tests cross-check the two implementations.

Usage: make_fixtures.py <target-dir>
"""
import os
import struct
import sys


def write_sfo(path, entries):
    """entries: list of (key, fmt, value) - fmt 0x0204 str, 0x0404 int."""
    entries = sorted(entries, key=lambda e: e[0])
    key_table = b""
    data_table = b""
    index = []
    for key, fmt, value in entries:
        key_off = len(key_table)
        key_table += key.encode("ascii") + b"\x00"
        while len(key_table) % 4:
            key_table += b"\x00"
        if fmt == 0x0204:
            raw = value.encode("utf-8") + b"\x00"
        else:
            raw = struct.pack("<I", value)
        data_len = len(raw)
        data_max = (data_len + 3) & ~3
        data_off = len(data_table)
        data_table += raw + b"\x00" * (data_max - data_len)
        index.append((key_off, fmt, data_len, data_max, data_off))
    key_start = 20 + 16 * len(entries)
    data_start = key_start + len(key_table)
    out = struct.pack("<I", 0x46535000)  # \0PSF stored little-endian
    out = out[:0] + b"\x00PSF"
    out += struct.pack("<IIII", 0x00000101, key_start, data_start, len(entries))
    for key_off, fmt, data_len, data_max, data_off in index:
        out += struct.pack("<HHIII", key_off, fmt, data_len, data_max, data_off)
    out += key_table + data_table
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "wb") as f:
        f.write(out)


def touch(path, data=b"x"):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "wb") as f:
        f.write(data)


def sfo_game(root, dirname, title_id, title, with_icon=True, with_eboot=True):
    d = os.path.join(root, "game", dirname)
    entries = [("APP_VER", 0x0204, "01.00"), ("CATEGORY", 0x0404, 0x4001)]
    if title_id is not None:
        entries.append(("TITLE_ID", 0x0204, title_id))
    if title is not None:
        entries.append(("TITLE", 0x0204, title))
    write_sfo(os.path.join(d, "PARAM.SFO"), entries)
    if with_icon:
        touch(os.path.join(d, "ICON0.PNG"), b"\x89PNG\r\n\x1a\nfake")
    if with_eboot:
        touch(os.path.join(d, "USRDIR", "EBOOT.BIN"), b"fake-eboot")
    else:
        os.makedirs(os.path.join(d, "USRDIR"), exist_ok=True)


def main():
    root = sys.argv[1]
    hdd = os.path.join(root, "hdd0")

    # ---- installed games ----
    sfo_game(hdd, "BLUS30377", "BLUS30377",
             "Call of Duty: Modern Warfare 2")
    sfo_game(hdd, "SVIZ00001", "SVIZ00001", "Neon Lounge")
    sfo_game(hdd, "BLUS31197DATA", "BLUS31197", "Some Game Data",
             with_eboot=False)
    sfo_game(hdd, "NOICON001", "NOICON001", "No Icon Game", with_icon=False)
    sfo_game(hdd, "NOTITLE01", "NOTITLE01", None)  # title falls back to dir
    # no SFO at all -> skipped
    touch(os.path.join(hdd, "game", "NOSFO0001", "USRDIR", "EBOOT.BIN"))
    # corrupt SFO -> skipped
    touch(os.path.join(hdd, "game", "CORRUPT01", "PARAM.SFO"),
          b"this is not an sfo at all, just junk bytes........")
    # truncated SFO (header claims entries that are not there) -> skipped
    bad = b"\x00PSF" + struct.pack("<IIII", 0x101, 20, 24, 3) + b"\x00" * 4
    touch(os.path.join(hdd, "game", "TRUNC0001", "PARAM.SFO"), bad)

    # ---- JB folders ----
    gt = os.path.join(hdd, "GAMES", "Gran Turismo 6 (USA) (En,Ja,Fr)", "PS3_GAME")
    write_sfo(os.path.join(gt, "PARAM.SFO"),
              [("APP_VER", 0x0204, "01.00"), ("TITLE_ID", 0x0204, "BCUS98296"),
               ("TITLE", 0x0204, "Gran Turismo®6")])
    touch(os.path.join(gt, "ICON0.PNG"), b"\x89PNG\r\n\x1a\nfake")
    touch(os.path.join(gt, "USRDIR", "EBOOT.BIN"), b"fake-eboot")
    os.makedirs(os.path.join(
        hdd, "GAMES", "Deadly Premonition - The Director's Cut (USA)"),
        exist_ok=True)

    # ---- PS3ISO: empty on his console ----
    os.makedirs(os.path.join(hdd, "PS3ISO"), exist_ok=True)

    # ---- PS2ISO ----
    ps2 = os.path.join(hdd, "PS2ISO")
    touch(os.path.join(ps2, "Manhunt 2 (USA) UNCENSORED.iso"))
    touch(os.path.join(ps2, "Manhunt 2 (USA) UNCENSORED.jpg"))
    touch(os.path.join(ps2, "Ar tonelico II - Melody of Metafalica (USA) (En,Ja).iso"))
    touch(os.path.join(ps2, "Ar tonelico II - Melody of Metafalica (USA) (En,Ja).7z"))
    touch(os.path.join(ps2, "Ys III - Wanderers from Ys (Japan).bin"))
    touch(os.path.join(ps2, "Ys III - Wanderers from Ys (Japan).cue"),
          b'FILE "Ys III - Wanderers from Ys (Japan).bin" BINARY\n')
    touch(os.path.join(ps2, "Ys III - Wanderers from Ys (Japan).jpg"))
    touch(os.path.join(ps2, "RE Sweet Home V.02b.BIN"))
    touch(os.path.join(ps2, "Game (Disc 1).iso"))
    touch(os.path.join(ps2, "Game (Disc 2).iso"))
    touch(os.path.join(ps2, "100% Orange #Juice?.iso"))
    touch(os.path.join(ps2, "Some Game.iso.CONFIG"))
    touch(os.path.join(ps2, "notes.txt"))

    # ---- PSXISO ----
    psx = os.path.join(hdd, "PSXISO")
    touch(os.path.join(psx, "Resident Evil - The Prison v1.2.bin"))
    touch(os.path.join(psx, "Resident Evil - The Prison v1.2.cue"),
          b'FILE "Resident Evil - The Prison v1.2.bin" BINARY\n')
    touch(os.path.join(psx, "Resident Evil - The Prison v1.2.m3u"),
          b"Resident Evil - The Prison v1.2.cue\n")
    touch(os.path.join(psx, "Resident Evil - The Prison v1.2.jpg"))
    touch(os.path.join(psx, "Track Game (Track 1).bin"))
    touch(os.path.join(psx, "Track Game (Track 2).bin"))

    # ---- PSPISO ----
    psp = os.path.join(hdd, "PSPISO")
    touch(os.path.join(psp, "Hatsune Miku - Project Diva (English v1.01)[Emulator Only].iso"))
    touch(os.path.join(psp, "Hatsune Miku - Project Diva (English v1.01)[Emulator Only].png"))
    touch(os.path.join(psp, "Ore no Imouto (English v1) Disc 1.iso"))
    touch(os.path.join(psp, "Ore no Imouto (English v1) Disc 2.iso"))

    # ---- ROMS ----
    n64 = os.path.join(hdd, "ROMS", "N64")
    touch(os.path.join(n64, "Super Mario 64 Internal Plexus (B3313)[UAA2 Anniversary Edition].z64"))
    touch(os.path.join(n64, "Conker's Bad Fur Day (Uncensored).z64"))
    touch(os.path.join(n64, "readme.txt"))
    touch(os.path.join(hdd, "ROMS", "loose.z64"))

    print("fixtures at", root)


if __name__ == "__main__":
    main()
