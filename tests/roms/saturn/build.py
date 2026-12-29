# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""Makes the Saturn's test ROM, and disc.bundle, a disc for it: a cue sheet and its files in one, with a track of data,
whose sectors 16 to 23 are to be added up, and one of sound. Run it here:

    python build.py
"""
import math
import struct
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
TOOL = HERE.parents[2] / "tools" / "testrom" / "asm.py"
SECTOR = 2048
SOUND_SECTORS = 150
MASK = 0xFFFFFFFF


def header():
    text = b"SEGA SEGASATURN " + b"VITRINE         " + b"TEST-1    V1.000" + b"20261229CD-1/1  " + b"JTUBKAEL        " + b"J" + b" " * 15
    return (text + b"VITRINE SATURN TEST".ljust(0x70)).ljust(16 * SECTOR, b"\0")


def disc():
    words = [(0x01234567 + 0x1357ABCF * at) & MASK for at in range(8 * SECTOR // 4 - 1)]
    data = header() + struct.pack(f">{len(words) + 1}I", *words, sum(words) & MASK)
    data = data.ljust(300 * SECTOR, b"\0")
    sound = b"".join(struct.pack("<hh", int(9000 * math.sin(2 * math.pi * 441 * at / 44100)),
                                 int(9000 * math.sin(2 * math.pi * 882 * at / 44100))) for at in range(100))
    sound = (sound * (SOUND_SECTORS * 588 // 100 + 1))[:SOUND_SECTORS * 2352]
    cue = (b'FILE "1.iso" BINARY\n  TRACK 01 MODE1/2048\n    INDEX 01 00:00:00\n'
           b'FILE "2.bin" BINARY\n  TRACK 02 AUDIO\n    INDEX 01 00:00:00\n')
    out = b"VTRCDIM1" + struct.pack("<I", 3)
    for name, content in ((b"disc.cue", cue), (b"1.iso", data), (b"2.bin", sound)):
        out += struct.pack("<I", len(name)) + name + struct.pack("<I", len(content)) + content
    return out


subprocess.run([sys.executable, TOOL, HERE / "saturn.asm", HERE / "saturn.bin", "--size", "0x4000"], check=True)
(HERE / "disc.bundle").write_bytes(disc())
