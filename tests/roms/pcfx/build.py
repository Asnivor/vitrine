# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""Makes the PC-FX's test ROM, and disc.bundle, a disc for it: a cue sheet and its files in one, with a track of sound and
one of data. The data are a sector to add up, a packed picture and samples. Run it here:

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
SOUND_SECTORS = 150  # FIRST_SECTOR in pcfx.asm
PART = 8 * SECTOR
MASK = 0xFFFFFFFF

# ---- the packed picture, as the HuC6271 has it: a JPEG's parts with codes of its own ----
ZIGZAG = sorted(range(64), key=lambda at: (at // 8 + at % 8, (at // 8 if (at // 8 + at % 8) % 2 else at % 8)))
STEP_CODES = {0: (3, 0), 2: (3, 1), 3: (3, 2), 4: (3, 3), 5: (3, 4), 6: (3, 5), 7: (3, 6), 1: (4, 14), 8: (6, 60), 9: (7, 122)}
COLOUR_STEP_CODES = {0: (2, 0), 1: (2, 1), 2: (2, 2), 3: (3, 6), 4: (4, 14), 5: (5, 30), 6: (6, 62), 7: (7, 126), 8: (8, 254)}


def codes(runs, short):
    """The codes of the other coefficients: the short ones by hand, the rest by their numbers."""
    values = list(short)
    values += [run << 4 | bits for run in range(16) for bits in range(1, 9) if run << 4 | bits not in short]
    values.append(0x10)
    out, at = {}, 0
    for length, first, count in runs:
        for code in range(first, first + count):
            out[values[at]] = (length, code)
            at += 1
    return out


NINES = [run << 4 | 9 for run in range(16)]
LUMA = codes([(2, 0, 2), (3, 4, 1), (4, 10, 2), (5, 24, 3), (5, 31, 1), (6, 54, 4), (7, 116, 3), (9, 476, 2), (11, 1912, 16),
              (12, 3856, 112)],
             [0x01, 0x02, 0x03, 0x04, 0x11, 0x05, 0x12, 0x21, 0x00, 0x06, 0x31, 0x41, 0x51, 0x13, 0x22, 0x61, 0x07, 0x71] + NINES)
CHROMA = codes([(2, 0, 2), (3, 4, 1), (4, 10, 2), (5, 24, 4), (5, 31, 1), (6, 56, 1), (7, 114, 5), (9, 476, 2), (11, 1912, 16),
                (12, 3856, 112)],
               [0x01, 0x02, 0x11, 0x03, 0x21, 0x04, 0x12, 0x31, 0x41, 0x00, 0x51, 0x05, 0x13, 0x22, 0x61, 0x71, 0x32, 0x81] + NINES)
STEPS = [2 + (at // 8 + at % 8) for at in range(64)]


class Bits:
    def __init__(self):
        self.text = ""

    def code(self, entry):
        self.text += format(entry[1], f"0{entry[0]}b")

    def number(self, value):
        bits = abs(value).bit_length()
        if bits:
            self.text += format(value if value > 0 else value + (1 << bits) - 1, f"0{bits}b")

    def bytes(self):
        text = self.text + "1" * (-len(self.text) % 8)
        data = bytes(int(text[at:at + 8], 2) for at in range(0, len(text), 8))
        return data.replace(b"\xFF", b"\xFF\0")


def coefficients(block):
    def wave(at, frequency):
        return math.sqrt(0.5) if frequency == 0 else math.cos((2 * at + 1) * frequency * math.pi / 16)
    out = []
    for v in range(8):
        for u in range(8):
            total = sum((block[y * 8 + x] - 128) * wave(x, u) * wave(y, v) for y in range(8) for x in range(8))
            out.append(round(total / 16 / STEPS[v * 8 + u]))
    return out


def put_block(bits, block, last, steps, table):
    values = coefficients(block)
    change = values[0] - last
    bits.code(steps[abs(change).bit_length()])
    bits.number(change)
    noughts = 0
    end = max((at for at in range(1, 64) if values[ZIGZAG[at]]), default=0)
    for at in range(1, end + 1):
        value = values[ZIGZAG[at]]
        if value == 0:
            noughts += 1
            continue
        while noughts > 15:
            bits.code(table[0x10])
            noughts -= 16
        bits.code(table[noughts << 4 | abs(value).bit_length()])
        bits.number(value)
        noughts = 0
    if end < 63:
        bits.code(table[0])
    return values[0]


def dot(x, y):
    """Y, U and V: rings before a sky that changes its colour."""
    ring = math.hypot(x - 128, (y - 24) * 1.5)
    light = 128 + 90 * math.cos(ring / 9) * max(0, 1 - ring / 140) + (y - 24)
    return max(0, min(255, light)), 60 + x * 0.55, 200 - x * 0.45


def colour_block(top):
    bits = Bits()
    luma, chroma = 0, [0, 0]
    for left in range(0, 256, 16):
        for x, y in ((0, 0), (0, 8), (8, 0), (8, 8)):
            luma = put_block(bits, [dot(left + x + at % 8, top + y + at // 8)[0] for at in range(64)], luma, STEP_CODES, LUMA)
        for part in range(2):
            block = [dot(left + at % 8 * 2 + 0.5, top + at // 8 * 2 + 0.5)[1 + part] for at in range(64)]
            chroma[part] = put_block(bits, block, chroma[part], COLOUR_STEP_CODES, CHROMA)
    body = bytes(STEPS) * 2 + bits.bytes()
    return b"\xFF\xFF" + struct.pack(">H", len(body) + 2) + body


def run_block(top, kind):
    """Slanting bars; `kind` says how the byte is shared out between the colour and the run."""
    shift = 4 - kind
    body = bytearray()
    dots = [1 + (x + y + top) // 12 % 15 for y in range(16) for x in range(256)]
    at = 0
    while at < len(dots):
        run = 1
        while at + run < len(dots) and dots[at + run] == dots[at] and run < 200:
            run += 1
        body += bytes([dots[at] << shift | run]) if run < 1 << shift else bytes([dots[at] << shift, run - 1])
        at += run
    data = bytes(body).replace(b"\xFF", b"\xFF\0")
    return bytes([0xFF, 0xF0 | kind]) + struct.pack(">H", len(data) + 2) + data


# ---- the samples ----
SIZES = [16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209,
         230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552]


def samples(count):
    level = step = 0
    codes_of, phase = [], 0.0
    for at in range(count):
        phase += 2 * math.pi * (300 + 900 * at / count) / 15734
        wanted = 9000 * math.sin(phase)
        size = SIZES[step]
        code = max(0, min(7, int(abs(wanted - level) / size)))
        code = max(0, code - 1) if (code + 1) * size > abs(wanted - level) + size / 2 else code
        change = size * (code + 1)
        minus = wanted < level
        level = max(-0x4000, min(0x3FFF, level - change if minus else level + change))
        step = max(0, min(48, step + (-1, -1, -1, -1, 2, 4, 6, 8)[code]))
        codes_of.append(code | (8 if minus else 0))
    return bytes(codes_of[at] | codes_of[at + 1] << 4 for at in range(0, count, 2))


def disc():
    sound = b"".join(struct.pack("<hh", int(9000 * math.sin(2 * math.pi * 441 * at / 44100)),
                                 int(9000 * math.sin(2 * math.pi * 882 * at / 44100))) for at in range(100))
    sound = (sound * (SOUND_SECTORS * 588 // 100 + 1))[:SOUND_SECTORS * 2352]
    words = [(0x01234567 + 0x1357ABCF * at) & MASK for at in range(511)]
    first = struct.pack("<512I", *words, sum(words) & MASK)
    picture = b"".join([colour_block(0), colour_block(16), colour_block(32), run_block(48, 0), run_block(64, 0),
                        run_block(80, 0)])
    assert len(picture) <= PART, len(picture)
    data = first + picture.ljust(PART, b"\0") + samples(2 * PART)
    cue = (b'FILE "1.bin" BINARY\n  TRACK 01 AUDIO\n    INDEX 01 00:00:00\n'
           b'FILE "2.iso" BINARY\n  TRACK 02 MODE1/2048\n    INDEX 01 00:00:00\n')
    out = b"VTRCDIM1" + struct.pack("<I", 3)
    for name, content in ((b"disc.cue", cue), (b"1.bin", sound), (b"2.iso", data)):
        out += struct.pack("<I", len(name)) + name + struct.pack("<I", len(content)) + content
    return out


subprocess.run([sys.executable, TOOL, HERE / "pcfx.asm", HERE / "pcfx.bin", "--size", "0x4000"], check=True)
(HERE / "disc.bundle").write_bytes(disc())
