# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""Makes characters.bin, our own contents for the EF9345's 8K character ROM: python tests/roms/vg5000/characters.py

Four sets of 128 characters of ten lines, bit 0 leftmost. Character c's line n is at its set + (c >> 2) * 64 + n * 4 + (c & 3).
Set 0 has the letters of common/font.asm (32 to 95) and, from 96, their first 32 again, which the chip puts its accents on;
the others have the character's own number in blocks: two by three in sets 1 and 2, in the second with gaps, one by seven in 3.
"""
import os
import re

here = os.path.dirname(os.path.abspath(__file__))
letters = []
for line in open(os.path.join(here, "..", "common", "font.asm"), encoding="utf-8"):
    if found := re.match(r"\s*db\s+([$0-9A-F,]+)", line):
        letters.append([int(f"{int(value[1:], 16):08b}"[::-1], 2) for value in found[1].split(",")])


def lines(kind, c):
    if kind == 0:
        if c < 32:
            return blocks(c, False)
        return [0] + letters[c - 32 if c < 96 else c - 64] + [0]
    if kind == 3:
        return [0xFF if n < 7 and c >> n & 1 else 0x81 for n in range(10)]
    return blocks(c, kind == 2)


def blocks(c, gaps):
    out = []
    for n in range(10):
        row = 0 if n < 3 else 1 if n < 7 else 2
        bits = c >> row * 2 & 3
        out.append(0 if gaps and n in (2, 6, 9) else (0x07 if gaps else 0x0F) * (bits & 1) | (0x70 if gaps else 0xF0) * (bits >> 1))
    return out


rom = bytearray(0x2000)
for kind in range(4):
    for c in range(128):
        for n, bits in enumerate(lines(kind, c)):
            rom[kind * 0x800 + (c >> 2) * 64 + n * 4 + (c & 3)] = bits
with open(os.path.join(here, "characters.bin"), "wb") as out:
    out.write(rom)
