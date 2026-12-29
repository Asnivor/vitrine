# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""Makes the two test boards for the CPS Changer, music.cps and qsound.cps, from the three sources beside this, and
qsound.bin, tables of our own in place of those in the QSound chip's ROM. Run it here:

    python build.py
"""
import math
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
TOOLS = HERE.parents[2] / "tools" / "testrom"
sys.path.insert(0, str(TOOLS))
from asm import our_letters  # noqa: E402

KIND = 0x180  # in the program
# The numbers in src/cores/cpschanger/cartridge.h
STREET_FIGHTER_2, WARRIORS_OF_FATE_HOME = 7, 0
CPS_B_21 = 5
PAL_IN_ORDER = 9
KICKS = 0x36


def assemble(name):
    with tempfile.TemporaryDirectory() as folder:
        out, listing = Path(folder) / "out.bin", Path(folder) / "out.lst"
        subprocess.run([sys.executable, TOOLS / "asm.py", HERE / name, out, "--list", listing], check=True)
        return out.read_bytes(), listing.read_text(encoding="utf-8").splitlines()


# ---- the graphics: eight dots in four bytes, the lowest plane first ----
def tile(width, height, dot):
    out = bytearray()
    for y in range(height):
        for left in range(0, width, 8):
            pens = [dot(left + x, y) for x in range(8)]
            out += bytes(sum((pen >> plane & 1) << (7 - x) for x, pen in enumerate(pens)) for plane in range(4))
    return bytes(out)


def graphics():
    out = bytearray(b"\xFF" * 0x280 * 64)

    def put(code, unit, data):
        out[code * unit * 64:code * unit * 64 + len(data)] = data

    letters = bytes(32 * 8) + bytes(our_letters())
    for code in range(33, 128):
        glyph = (letters[code * 8:code * 8 + 8] + bytes(8))[:8]
        # The same in both halves: a column has the left one or the right one.
        put(code, 1, tile(16, 8, lambda x, y: 1 if glyph[y] << (x & 7) & 0x80 else 15))
    put(0x80, 2, tile(16, 16, lambda x, y: x))
    put(0x81, 2, tile(16, 16, lambda x, y: 1 + x // 2 if x <= y else 9 if y < 3 else 15))
    for code, number in ((0x90, 1), (0x91, 2), (0x92, 5), (0xA0, 3), (0xA1, 4), (0xA2, 6)):
        glyph = letters[(48 + number) * 8:][:8]
        put(code, 2, tile(16, 16, lambda x, y: 14 if x in (0, 15) or y in (0, 15) else
                          1 if 4 <= x < 12 and 4 <= y < 12 and glyph[y - 4] << (x - 4) & 0x80 else 2 + number))
    put(0x40, 8, tile(32, 32, lambda x, y: (abs(2 * x - 31) + abs(2 * y - 31)) // 4 % 8 + (8 if x < 16 and y < 16 else 0)
                      if abs(2 * x - 31) + abs(2 * y - 31) < 32 and x + y != 8 else 15))
    return bytes(out)


# ---- the sounds ----
STEPS = [int(16 * 1.1 ** step) for step in range(49)]


def adpcm(levels):
    signal = step = 0
    values = []
    for level in levels:
        size = STEPS[step]
        rest = level - signal
        value = 8 if rest < 0 else 0
        value |= min(7, abs(rest) * 4 // size)
        change = size // 8 + sum(size >> 2 - bit for bit in range(3) if value >> bit & 1)
        signal = max(-2048, min(2047, signal - change if value & 8 else signal + change))
        step = max(0, min(48, step + (-1, -1, -1, -1, 2, 4, 6, 8)[value & 7]))
        values.append(value)
    return bytes(high << 4 | low for high, low in zip(values[::2], values[1::2]))


def voices():
    drum = adpcm([int(1500 * math.exp(-at / 700) * math.sin(at * 0.5 * math.exp(-at / 1500))) for at in range(3000)])
    bell = adpcm([int(1200 * math.exp(-at / 1200) * math.sin(at * 0.9)) for at in range(4000)])
    table = bytearray(0x400)
    data = b""
    for number, sound in ((1, drum), (2, bell)):
        first = 0x400 + len(data)
        table[number * 8:number * 8 + 6] = first.to_bytes(3, "big") + (first + len(sound) - 1).to_bytes(3, "big")
        data += sound
    return bytes(table) + data


def waves():
    """16K of eight bits, 64 a period."""
    return bytes(round(100 * math.sin(at * math.pi / 32) * (0.6 + 0.4 * math.sin(at * math.pi / 8192))) & 0xFF
                 for at in range(0x4000))


def tables():
    """The chip's 4K words: the places' four curves from 110h, the ADPCM's steps and a filter that lets all through."""
    words = [0] * 0x1000
    for place in range(33):
        for side, angle in ((0, place), (196, 32 - place)):
            words[0x110 + side + place] = -round(0x2000 * math.sin(angle * math.pi / 64))
            words[0x110 + side + 98 + place] = -round(0x1800 * math.sin(angle * math.pi / 64))
    for step in range(16):
        words[0x9DC + step] = (154, 154, 128, 102, 77, 58, 58, 58, 58, 58, 58, 58, 77, 102, 128, 154)[step]
    for first in range(0xD53, 0xD53 + 5 * 95, 95):
        words[first + 47] = -0x3000
        words[first + 57] = -0x1000
    return struct.pack("<4096h", *words) + bytes(0x4000)


# ---- the Kabuki: one byte is another as an instruction than as data ----
SWAPS1, SWAPS2, ADDRESS, FLIPS = 0x01234567, 0x54163072, 0x5151, 0x51


def swap(value, key, select, highest_first):
    for pair in range(4):
        digit = key >> 4 * (3 - pair if highest_first else pair) & 7
        if select >> digit & 1:
            low = pair * 2
            value = value & ~(3 << low) | (value >> low & 1) << low + 1 | (value >> low + 1 & 1) << low
    return value


def turn(value):
    return (value << 1 | value >> 7) & 0xFF


def decoded(value, select):
    value = turn(swap(value, SWAPS1 & 0xFFFF, select & 0xFF, False))
    value = turn(swap(value, SWAPS1 >> 16, select & 0xFF, True) ^ FLIPS)
    value = turn(swap(value, SWAPS2 & 0xFFFF, select >> 8 & 0xFF, True))
    return swap(value, SWAPS2 >> 16, select >> 8 & 0xFF, False)


def instructions(listing):
    """The addresses that the Z80 fetches from as instructions: a prefix is followed by another."""
    found = set()
    for line in listing:
        code, source = line[6:30].split(), line[31:].split(";")[0].split()
        if source and source[0].endswith(":"):
            source = source[1:]
        if code and source and source[0] not in ("db", "dw", "ds", "align"):
            at = int(line[:4], 16)
            found.add(at)
            if code[0] in ("CB", "ED", "DD", "FD"):
                found.add(at + 1)
    return found


def scrambled(program, listing):
    run = instructions(listing)
    out = bytearray()
    for at, byte in enumerate(program):
        select = at + ADDRESS if at in run else (at ^ 0x1FC0) + ADDRESS + 1
        out.append(next(value for value in range(256) if decoded(value, select) == byte))
    return bytes(out)


def board(game, player3, *parts):
    head = b"VCPS\1" + bytes((game, CPS_B_21, PAL_IN_ORDER, player3)).ljust(11, b"\0")
    return (head + struct.pack("<4I", *(len(part) for part in parts))).ljust(64, b"\0") + b"".join(parts)


main, _ = assemble("board.asm")
music, _ = assemble("music.asm")
later, listing = assemble("qsound.asm")
music = music.ljust(0x8000, b"\0") + bytes(0x4000) + b"\x08".ljust(0x4000, b"\0")
later = scrambled(later, listing).ljust(0x8000, b"\0") + b"".join(bytes((bank,)).ljust(0x4000, b"\0") for bank in range(4))
(HERE / "music.cps").write_bytes(board(STREET_FIGHTER_2, KICKS, main, music, voices(), graphics()))
with_qsound = main[:KIND + 1] + b"\1" + main[KIND + 2:]
(HERE / "qsound.cps").write_bytes(board(WARRIORS_OF_FATE_HOME, 0, with_qsound, later, waves(), graphics()))
(HERE / "qsound.bin").write_bytes(tables())
