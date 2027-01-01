# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""Makes the Jaguar's test ROMs, program.jag, a program as the Jaguar Server had them, and disc.bundle, a Jaguar CD's disc: a cue sheet and its files in one, with a session of
sound and one of data. Run it here:

    python build.py
"""
import math
import struct
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
TOOL = HERE.parents[2] / "tools" / "testrom" / "asm.py"
SECTOR = 2352
SOUND_SECTORS = 75
FIRST_SECTORS = 20
SECOND_SECTORS = 12
MARKER = b"VTRC" * 16


def track(data, sectors):
    """Long words as a Jaguar's disc has them: from the right channel on, and each half with its lower byte first."""
    data = data.ljust(len(data) + len(data) % 2, b"\0")
    halves = b"".join(data[at + 1:at + 2] + data[at:at + 1] for at in range(0, len(data), 2))
    return (b"\0\0" + halves).ljust(sectors * SECTOR, b"\0")


def disc():
    sound = b"".join(
        struct.pack("<hh", int(9000 * math.sin(2 * math.pi * 441 * at / 44100)),
                    int(9000 * math.sin(2 * math.pi * 882 * at / 44100)))
        for at in range(100)) * (SOUND_SECTORS * 588 // 100 + 1)
    words = b"".join(struct.pack(">I", (0x01234567 + 0x1357ABCF * at) & 0xFFFFFFFF) for at in range(256))
    cue = (b'REM SESSION 01\nFILE "1.bin" BINARY\n  TRACK 01 AUDIO\n    INDEX 01 00:00:00\nREM SESSION 02\n'
           b'FILE "2.bin" BINARY\n  TRACK 02 AUDIO\n    INDEX 01 00:00:00\n'
           b'FILE "3.bin" BINARY\n  TRACK 03 AUDIO\n    INDEX 01 00:00:00\n')
    files = [(b"disc.cue", cue), (b"1.bin", sound[:SOUND_SECTORS * SECTOR]),
             (b"2.bin", track(b"THE SECOND TRACK", FIRST_SECTORS)),
             (b"3.bin", track(MARKER + words + b"THE DISC SAYS SO\0", SECOND_SECTORS))]
    out = b"VTRCDIM1" + struct.pack("<I", len(files))
    for name, data in files:
        out += struct.pack("<I", len(name)) + name + struct.pack("<I", len(data)) + data
    return out


for source, target, size in (("jaguar.asm", "jaguar.bin", 0x2000), ("cartridge.asm", "cartridge.j64", 0x2000),
                             ("unit.asm", "unit.bin", 0x1000)):
    subprocess.run([sys.executable, TOOL, HERE / source, HERE / target, "--size", str(size)], check=True)
PROGRAM = HERE / "program.jag"
subprocess.run([sys.executable, TOOL, HERE / "program.asm", PROGRAM, "--size", "256"], check=True)
code = PROGRAM.read_bytes()
PROGRAM.write_bytes(struct.pack(">HI22x4sHIII", 0x601A, len(code) + 18, b"JAGR", 3, 0x5000, len(code), 0x5000) + code)
(HERE / "disc.bundle").write_bytes(disc())
