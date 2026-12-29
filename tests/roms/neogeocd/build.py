# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""Makes console.bin, what stands in for the Neo Geo CD's ROM in the tests, and disc.bundle, the disc for it: a cue sheet and its
file in one, with a track of data and one of sound. Run it here:

    python build.py
"""
import math
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
NEOGEO = HERE.parent / "neogeo"
sys.path.insert(0, str(NEOGEO))
from graphics import characters, samples, swapped, tiles  # noqa: E402

DATA_SECTORS = 40
SOUND_SECTORS = 60


def assemble(source, size):
    with tempfile.TemporaryDirectory() as folder:
        out = Path(folder) / "out.bin"
        tool = HERE.parents[2] / "tools" / "testrom" / "asm.py"
        subprocess.run([sys.executable, tool, source, out, "--size", str(size)], check=True)
        return out.read_bytes()


def through_window(data):
    """The tiles as the 68000 has to write them for the video chip to find them so."""
    return bytes(data[at & ~3 | (2, 0, 3, 1)[at & 3]] for at in range(len(data)))


# ---- a CD's sectors (ECMA-130) ----
def crc(data):
    value = 0
    for byte in data:
        value ^= byte
        for _ in range(8):
            value = value >> 1 ^ (0xD8018001 if value & 1 else 0)
    return value


def twice(value):
    return value << 1 ^ (0x11D if value & 0x80 else 0)


BACK = {value ^ twice(value): value for value in range(256)}


def parity(data, major_count, minor_count, major_step, minor_step):
    first, second = bytearray(), bytearray()
    size = major_count * minor_count
    for major in range(major_count):
        at = (major >> 1) * major_step + (major & 1)
        a = b = 0
        for _ in range(minor_count):
            a = twice(a ^ data[at])
            b ^= data[at]
            at = (at + minor_step) % size
        a = BACK[twice(a) ^ b]
        first.append(a)
        second.append(a ^ b)
    return bytes(first + second)


def coded(value):
    return value // 10 << 4 | value % 10


def sector(number, data):
    at = number + 150
    head = bytes([coded(at // 4500), coded(at // 75 % 60), coded(at % 75), 1])
    out = b"\0" + b"\xff" * 10 + b"\0" + head + data.ljust(2048, b"\0")
    out += struct.pack("<I", crc(out)) + bytes(8)
    out += parity(out[12:], 86, 24, 2, 86)
    return out + parity(out[12:], 52, 43, 86, 88)


def disc():
    text = b"THE DISC IS GOOD\0"
    sectors = [bytearray(sector(number, text if number == 16 else b"SECTOR %d\0" % number)) for number in range(DATA_SECTORS)]
    sectors[16][16 + 12] ^= 0x5A  # a letter that only the correction puts right
    sound = b"".join(
        struct.pack("<hh", int(9000 * math.sin(2 * math.pi * 441 * at / 44100)),
                    int(9000 * math.sin(2 * math.pi * 882 * at / 44100)))
        for at in range(100)) * (SOUND_SECTORS * 588 // 100 + 1)
    cue = (b'FILE "disc.bin" BINARY\n  TRACK 01 MODE1/2352\n    INDEX 01 00:00:00\n'
           b"  TRACK 02 AUDIO\n    INDEX 01 00:00:%02d\n" % DATA_SECTORS)
    files = [(b"disc.cue", cue), (b"disc.bin", b"".join(sectors) + sound[:SOUND_SECTORS * 2352])]
    out = b"VTRCDIM1" + struct.pack("<I", len(files))
    for name, data in files:
        out += struct.pack("<I", len(name)) + name + struct.pack("<I", len(data)) + data
    return out


sound_program = assemble(NEOGEO / "sound.asm", 0x10000)
assert set(sound_program[0x800:0xC000]) == {0xFF}  # nothing is there
rom = bytearray(assemble(HERE / "console.asm", 0x8000))
for place, part in ((0x4000, characters()), (0x5000, through_window(tiles())), (0x6000, sound_program[:0x800]),
                    (0x7000, samples())):
    assert len(part) <= 0x1000 and set(rom[place:place + len(part)]) == {0xFF}
    rom[place:place + len(part)] = part
(HERE / "console.bin").write_bytes(swapped(rom))
(HERE / "disc.bundle").write_bytes(disc())
