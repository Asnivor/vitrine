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
sys.path.insert(0, str(HERE))
from graphics import characters, samples, swapped, tiles  # noqa: E402


def assemble(name, size):
    with tempfile.TemporaryDirectory() as folder:
        out = Path(folder) / "out.bin"
        subprocess.run([sys.executable, TOOLS / "asm.py", HERE / name, out, "--size", str(size)], check=True)
        return out.read_bytes()


(HERE / "console.bin").write_bytes(swapped(assemble("console.asm", 0x1000)))
parts = [swapped(assemble("cartridge.asm", 0x4000)), characters(), assemble("sound.asm", 0x10000), samples(), b"", tiles()]
head = b"NEO\1" + struct.pack("<10I", *(len(part) for part in parts), 2026, 0, 0, 0) + b"Vitrine test".ljust(33, b"\0")
(HERE / "cartridge.neo").write_bytes(head.ljust(4096, b"\0") + b"".join(parts))
