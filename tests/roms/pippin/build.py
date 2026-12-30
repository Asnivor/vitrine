# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""Makes the Pippin's test ROM, whole and as ROM 1.0's four chips hold it (U4 first), the program for its Cuda, and disc.bundle: a cue
sheet and its files in one, with a track of data, whose fifth sector is to be added up, and one of sound. Run it here:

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


def disc():
    words = [(0x01234567 + 0x1357ABCF * at) & MASK for at in range(SECTOR // 4 - 1)]
    data = bytes(4 * SECTOR) + struct.pack(f">{len(words) + 1}I", *words, sum(words) & MASK)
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


def chips(rom):
    """Each of the four has every fourth pair of bytes, the second of them first; one after another here."""
    return b"".join(bytes(rom[at * 4 + chip * 2 + (1 - odd)] for at in range(0, len(rom) // 4, 2) for odd in range(2))
                    for chip in range(4))


for name, size in (("pippin", 0x4000), ("cuda", 0x1100)):
    subprocess.run([sys.executable, TOOL, HERE / f"{name}.asm", HERE / f"{name}.bin", "--size", str(size)], check=True)
(HERE / "chips.bin").write_bytes(chips((HERE / "pippin.bin").read_bytes()))
(HERE / "disc.bundle").write_bytes(disc())
