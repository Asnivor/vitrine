# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""Puts msu.bin (msu.asm's program) together with the MSU-1's files into msu1.bin, the one medium that Vitrine makes of
a game and the files beside it (src/cores/snes/msu1.cpp): 512 bytes of data, each its own number, and as track 1 a
square wave of 441 Hz, louder on the left, that goes round after its first tenth of a second. Run it here:

    python msu.py
"""
import struct
from pathlib import Path

HERE = Path(__file__).resolve().parent
HALF = 50  # samples at 44,100 a second
rom = (HERE / "msu.bin").read_bytes()
data = bytes(i & 0xFF for i in range(512))
wave = (struct.pack("<hh", 9000, 3000) * HALF + struct.pack("<hh", -9000, -3000) * HALF)
track = b"MSU1" + struct.pack("<I", 4410 - 10) + wave * 88
parts = [(0, 0, rom), (1, 0, data), (2, 1, track)]
out = b"Vitrine MSU-1 01" + struct.pack("<I", len(parts))
out += b"".join(struct.pack("<IIQ", kind, number, len(part)) for kind, number, part in parts)
(HERE / "msu1.bin").write_bytes(out + b"".join(part for _, _, part in parts))
