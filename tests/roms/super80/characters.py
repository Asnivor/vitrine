# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""Makes characters.bin, our own contents for the Super-80s' character ROMs: python tests/roms/super80/characters.py

A character has sixteen bytes, bit 7 leftmost. Three sets follow each other:
  0000  1K, the V1.2's 64 characters: 40 to 5F and then 20 to 3F; a byte's address has the line's bit 3 lowest
  0400  4K, the El Graphix 4's 256, wired alike: letters from 20 to 7F, the first 32 in blocks with their number, and all of
        it inverted from 80; the V2.2's ROM is its first half
  1400  2K, the 6845 machines' 128, line after line
"""
import os
import re

here = os.path.dirname(os.path.abspath(__file__))
letters = []
for line in open(os.path.join(here, "..", "common", "font.asm"), encoding="utf-8"):
    if found := re.match(r"\s*db\s+([$0-9A-F,]+)", line):
        letters.append([int(value[1:], 16) for value in found[1].split(",")])


def lines(c):
    if c < 32:
        return [0xF0 * (c >> n // 2 & 1) | 0x01 for n in range(10)]
    return [0] + letters[c - 32 if c < 96 else c - 64] + [0]


def interleaved(rows):
    out = [0] * 16
    for n, row in enumerate(rows):
        out[(n & 7) << 1 | n >> 3] = row
    return out


rom = []
for c in [*range(64, 96), *range(32, 64)]:
    rom += interleaved(lines(c))
for c in range(256):
    rom += interleaved([row ^ (0xFF if c > 127 else 0) for row in lines(c & 127)])
for c in range(128):
    rom += lines(c) + [0] * 6
with open(os.path.join(here, "characters.bin"), "wb") as out:
    out.write(bytes(rom))
