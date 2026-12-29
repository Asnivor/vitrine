# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""Makes the Super A'Can's test ROMs from the three sources beside this: the console's three, and the cartridge with its
font, tiles, maps and tables. Run it here:

    python build.py

The files have the bytes of each word changed over, as those of the real ones have.
"""
import math
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
TOOLS = HERE.parents[2] / "tools" / "testrom"
sys.path.insert(0, str(TOOLS))
from asm import our_letters  # noqa: E402


def assemble(name, size):
    with tempfile.TemporaryDirectory() as folder:
        out, listing = Path(folder) / "out.bin", Path(folder) / "out.lst"
        subprocess.run([sys.executable, TOOLS / "asm.py", HERE / name, out, "--size", str(size), "--list", listing], check=True)
        return bytearray(out.read_bytes()), listing.read_text(encoding="utf-8").splitlines()


def turned(data):
    out = bytearray(data)
    out[0::2], out[1::2] = data[1::2], data[0::2]
    return bytes(out)


def place(listing, label):
    """The address of the line that begins with a label."""
    return next(int(line[:4], 16) for line in listing if line[31:].startswith(label + ":"))


# ---- the picture's memory ----
def tile4(dot):
    return bytes(dot(x, y) << 4 | dot(x + 1, y) for y in range(8) for x in range(0, 8, 2))


def font():
    """Two bits a dot, in the third colour; tile 1 is a board."""
    out = bytearray(0x800)
    letters = bytes(our_letters())
    for index, row in enumerate(letters):
        wide = sum(3 << 2 * bit for bit in range(8) if row >> bit & 1)
        out[0x200 + index * 2:0x202 + index * 2] = wide.to_bytes(2, "big")
    out[0x10:0x20] = (b"\x55\xAA" * 4 + b"\xAA\x55" * 4)
    return bytes(out[:0x800])


def tiles():
    """1 to 4 are a picture of 16 by 16 dots, 5 a slope, 6 a board, 7 full."""
    def disc(x, y):
        away = math.hypot(x - 7.5, y - 7.5)
        return 0 if away > 7.8 else 1 + int(away) if x + y > 6 else 12

    out = [bytes(32)]
    out += [tile4(lambda x, y, left=left, top=top: disc(left + x, top + y)) for top in (0, 8) for left in (0, 8)]
    out.append(tile4(lambda x, y: x + 1))
    out.append(tile4(lambda x, y: 9 if (x ^ y) & 4 else 2 + y))
    out.append(tile4(lambda x, y: 8))
    return b"".join(out).ljust(0x400, b"\0")


FIRST = 0x10000


def maps():
    """From 10000h."""
    out = bytearray(0x6C00)

    def put(at, *words):
        struct.pack_into(f">{len(words)}H", out, at - FIRST, *(word & 0xFFFF for word in words))

    for row in range(17, 21):
        for column in range(64):
            put(FIRST + (row * 64 + column) * 2, 0x1005 if (column + row) % 3 else 0)
    for row in range(16, 22):
        for column in range(64):
            put(0x11000 + (row * 64 + column) * 2, 0x2006 | (column & 3) << 10 if column % 8 < 6 else 0)
    for row in range(32):
        for column in range(64):
            put(0x13000 + (row * 64 + column) * 2, 0x2001 if (row ^ column) & 4 else 0)
    for row in range(16):
        for column in range(16):
            edge = row in (0, 15) or column in (0, 15)
            put(0x14000 + (row * 16 + column) * 2, 0x3007 if edge else 0x4005 | (row & 3) << 10 if (row ^ column) & 1 else 0x5006)
    same, double = 5 << 11, 2 << 11  # widths; the heights' are 2 and 1
    disc = 0x5600
    sprites = [
        (2 << 13 | 1 << 9 | 16, 0x1001, same | 176, disc),
        (1 << 13 | 1 << 9 | 40, 0x1001, double | 200, disc),
        (2 << 13 | 1 << 9 | 40, 0x1C01, same | 240, disc),
        (4 << 13 | 1 << 9 | 40, 0x1001, 11 << 11 | 264, disc),
        (2 << 13 | 60, 0x1000, same | 240, 0x8000 | 5 | 0x6000),
        (2 << 13 | 1 << 9 | 84, 0x1101, same | 1 << 9 | 200, disc),
        (1 << 13 | 1 << 9 | 80, 0x1009, double | 1 << 9 | 220, disc),
        (2 << 13 | 1 << 9 | 86, 0x1201, same | 206, disc),
        (2 << 13 | 1 << 9 | 0x1F8, 0x1001, same | 0x1F8, disc),
    ]
    for index, sprite in enumerate(sprites):
        put(0x15000 + index * 8, *sprite)
    put(0x15800, 0x7001, 0x7002, 0x7003, 0x7004)
    for line in range(240):
        away = 30 ** 2 - (line - 190) ** 2
        half = int(math.sqrt(away)) if away > 0 else 0
        put(0x16000 + line * 4, 70 - half, 70 + half)
        put(0x16400 + line * 2, round(6 * math.sin(line * math.pi / 8)))
        put(0x16800 + line * 2, line ^ 7)
    put(0x16A40, 308, 314)
    return bytes(out)


boot, _ = assemble("boot.asm", 0x1000)
(HERE / "boot.bin").write_bytes(turned(boot))

sound, listing = assemble("sound.asm", 0x4000)
sound[0x2000:0x2200] = bytes(0x80 + round(100 * math.sin(at * math.pi / 32)) for at in range(0x200))
vectors = struct.pack("<3H", place(listing, "nmi"), place(listing, "start"), place(listing, "irq"))
(HERE / "sound1.bin").write_bytes(bytes(sound[:0x1000]) + turned(sound[0x1000:0x2000]))
(HERE / "sound2.bin").write_bytes(turned(sound[0x2000:]))

cartridge, listing = assemble("cartridge.asm", 0x10000)
at = place(listing, "vectors")
cartridge[at:at + 6] = vectors
cartridge[0x3000:0x3800] = font()
cartridge[0x3800:0x3C00] = tiles()
cartridge[0x4000:0xAC00] = maps()
(HERE / "cartridge.bin").write_bytes(turned(cartridge))
