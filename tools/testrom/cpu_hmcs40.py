# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""Hitachi's HMCS40 family, for asm.py; use --scattered and --fill 0. Words of ten bits: addresses and --size count
words, and the file has their low byte first. A page starts at its place $3F, where the source has its first word.

The mnemonics are Hitachi's, with X and Y after them for the exchange of a pointer (`lamx`, `xspxy`). `br` stays in its
page and `cal` goes to page 0; `jmp` and `call` go anywhere, in two words with LPU. DB is
`decb`, as `db` puts bytes into the ROM. After the program (words $800, or
$400 for the HMCS43) come the patterns, which don't scatter."""
from shift_counter import Pages

ADDRESSES_WORDS = True


def following(place):
    high, second = place >> 5 & 1, place >> 4 & 1
    bit = 1 if place == 0x1F else 0 if place == 0x3F else int(high == second)
    return (place << 1 | bit) & 0x3F


PAGES = Pages(64, following, 0x3F)

PLAIN = {
    "nop": 0x000, "blem": 0x024, "amc": 0x030, "am": 0x034, "lta": 0x03C, "lxa": 0x040, "das": 0x045, "daa": 0x046,
    "rec": 0x04C, "sec": 0x04F, "lya": 0x050, "iy": 0x054, "ayy": 0x058, "lba": 0x060, "ib": 0x064, "sed": 0x090,
    "td": 0x094, "seif1": 0x0A0, "secf": 0x0A1, "seif0": 0x0A2, "seie": 0x0A4, "setf": 0x0A5, "lay": 0x118,
    "or": 0x120, "anem": 0x124, "tif1": 0x1A0, "ti1": 0x1A1, "tif0": 0x1A2, "ti0": 0x1A3, "ttf": 0x1A5, "rotr": 0x224,
    "rotl": 0x225, "smc": 0x230, "alem": 0x234, "lat": 0x23C, "laspx": 0x240, "nega": 0x244, "tc": 0x24F,
    "laspy": 0x250, "dy": 0x254, "syy": 0x258, "lab": 0x260, "decb": 0x267, "red": 0x290, "reif1": 0x2A0, "recf": 0x2A1,
    "reif0": 0x2A2, "reie": 0x2A4, "retf": 0x2A5, "comb": 0x320, "bnem": 0x324, "rtni": 0x3A4, "rtn": 0x3A7,
}
POINTERS = {"xsp": (0x000, 3), "lam": (0x008, 3), "lbm": (0x020, 3), "lmaiy": (0x110, 1), "lmady": (0x114, 1),
            "xma": (0x208, 3), "xmb": (0x220, 3)}
# a nibble with its bits the other way round
REVERSED = {"lmiiy": 0x010, "lai": 0x070, "ai": 0x080, "lxi": 0x140, "lyi": 0x150, "lbi": 0x160, "lti": 0x170,
            "mnei": 0x210, "alei": 0x270, "ynei": 0x280}
NUMBER = {"sem": (0x004, 4), "sedd": (0x0D0, 4), "tm": (0x200, 4), "rem": (0x204, 4), "redd": (0x2D0, 4),
          "lar": (0x0C0, 8), "lbr": (0x0E0, 8), "lra": (0x2C0, 8), "lrb": (0x2E0, 8), "tbr": (0x360, 8),
          "p": (0x368, 8), "xamr": (0x0F0, 16), "lpu": (0x340, 32)}


def with_pointers(op):
    for tail, bits in (("xy", 3), ("x", 1), ("y", 2), ("", 0)):
        name = op.removesuffix(tail) if tail else op
        if op.endswith(tail) and name in POINTERS and bits & ~POINTERS[name][1] == 0:
            return POINTERS[name][0] | bits
    return None


def assemble(asm, op, args):
    if not args:
        return [PLAIN[op]] if op in PLAIN else [with_pointers(op)] if with_pointers(op) is not None else None
    if len(args) != 1:
        return None
    if op == "br":
        return [0x1C0 | PAGES.place(asm, args[0])]
    if op in ("jmp", "call", "cal"):
        to = asm.value(args[0])
        if op == "cal" and to >= 64 and asm.passno == 2:
            raise ValueError(f"{args[0]} isn't in page 0")
        last = (0x1C0 if op == "jmp" else 0x3C0) | PAGES.places[to % 64]
        return [last] if op == "cal" else [0x340 | to // 64 & 0x1F, last]
    value = asm.value(args[0])
    if op in REVERSED and 0 <= value < 16:
        return [REVERSED[op] | int(f"{value:04b}"[::-1], 2)]
    if op in NUMBER and 0 <= value < NUMBER[op][1]:
        return [NUMBER[op][0] | value]
    return None


def scatter(rom):
    words = [(rom[at] << 8 | rom[at + 1]) & 0x3FF for at in range(0, len(rom), 2)]
    program = len(words) // 0x400 * 0x400
    out = list(words)
    for at in range(program):
        out[at // 64 * 64 + PAGES.places[at % 64]] = words[at]
    return b"".join(word.to_bytes(2, "little") for word in out)
