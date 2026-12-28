# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""Makes console.bin, the console's ROM of the tests (which is there 32 times over), and cartridge.neo, from the three sources beside this. Run it here:

    python build.py
"""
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
        out = Path(folder) / "out.bin"
        subprocess.run([sys.executable, TOOLS / "asm.py", HERE / name, out, "--size", str(size)], check=True)
        return out.read_bytes()


def swapped(data):
    """The 68000's ROMs have the low byte of a word first."""
    out = bytearray(data)
    out[0::2], out[1::2] = data[1::2], data[0::2]
    return bytes(out)


def characters():
    """Eight by eight dots, the letters at their own codes: two columns after the other, two dots in a byte."""
    letters = bytes(32 * 8) + bytes(our_letters())
    out = bytearray()
    for at in range(0, 128 * 8, 8):
        rows = (letters[at:at + 8] + bytes(8))[:8]
        for left in (4, 6, 0, 2):
            out += bytes((row >> 7 - left & 1) | (row >> 6 - left & 1) << 4 for row in rows)
    return bytes(out)


def tile(dot):
    """Sixteen by sixteen, dot(x, y) from 0 to 15: the right half first, each line's four planes 0, 2, 1 and 3."""
    out = bytearray()
    for half in (8, 0):
        for y in range(16):
            for plane in (0, 2, 1, 3):
                out.append(sum((dot(half + x, y) >> plane & 1) << x for x in range(8)))
    return bytes(out)


def tiles():
    letters = our_letters()

    def with_number(number):
        glyph = letters[(16 + number) * 8:][:8]
        return lambda x, y: (15 if x in (0, 15) or y in (0, 15) else
                             7 if 4 <= x < 12 and 4 <= y < 12 and glyph[y - 4] << (x - 4) & 0x80 else number + 1)

    slope = tile(lambda x, y: 0 if x + y > 22 else 1 + (x + 2 * y) % 15)
    mark = tile(lambda x, y: 15 if x == y or y == 15 else 1 + x // 2 if x < y else 0)
    moving = [tile(with_number(number)) for number in range(8)]
    all_of_them = [bytes(128), slope, mark] + [bytes(128)] * 5 + moving
    return b"".join(all_of_them)


def samples():
    """2K for the channels of one rate, a tone that fades, and 2K for the other, one that rises."""
    first = b""
    for at in range(512):
        loud = max(1, 7 - at // 80)
        first += bytes([loud << 4 | loud, 0, (8 | loud) << 4 | 8 | loud, 0x80])
    second = b"".join(bytes([0x44] * (9 - at // 32) + [0xCC] * (9 - at // 32)) for at in range(256))[:2048]
    return first + second.ljust(2048, b"\0")


(HERE / "console.bin").write_bytes(swapped(assemble("console.asm", 0x1000)))
parts = [swapped(assemble("cartridge.asm", 0x4000)), characters(), assemble("sound.asm", 0x10000), samples(), b"", tiles()]
head = b"NEO\1" + struct.pack("<10I", *(len(part) for part in parts), 2026, 0, 0, 0) + b"Vitrine test".ljust(33, b"\0")
(HERE / "cartridge.neo").write_bytes(head.ljust(4096, b"\0") + b"".join(parts))
