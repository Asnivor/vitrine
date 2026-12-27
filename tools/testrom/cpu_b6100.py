# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""Rockwell's B6100, for asm.py; use --scattered. `tra` jumps and `call` goes to the subroutines' page, both of them after
the next instruction, which is skipped. Constants are written as they are, not as the chip has them. `exc 0,1` and
`exc 0,-1` step the address."""
from shift_counter import Pages


def following(place):
    feedback = int(place & 0x3E == 0) ^ (place >> 1 ^ place) & 1
    return place >> 1 | feedback << 5


PAGES = Pages(64, following)
scatter = PAGES.scatter

PLAIN = {"nop": 0x00, "tc": 0x01, "tkb": 0x02, "tkbs": 0x03, "sc": 0x0C, "rsc": 0x0D, "ret": 0x18, "read": 0x6F,
         "addc": 0x70, "addcs": 0x71, "add": 0x72, "adds": 0x73, "kseg": 0x74, "atbz": 0x76, "atb": 0x77, "comp": 0x78,
         "tam": 0x7C}
LOWER = {0: 0x3C, 7: 0x20, 8: 0x2C, 9: 0x28, 10: 0x24, 11: 0x1C}
STEPS = {0: 0x58, 1: 0x54, -1: 0x5C}
FILES = {"lda": 0x50, "tm": 0x08, "sm": 0x10, "rsm": 0x14}


def assemble_with(plain, asm, op, args):
    if op in plain and not args:
        return [plain[op]]
    if op in ("lb", "exc") and len(args) == 2:
        first, second = (asm.value(text) for text in args)
        return [(LOWER if op == "lb" else STEPS)[second] | first]
    if len(args) != 1:
        return None
    if op in ("tra", "call"):
        return [0xC0 | PAGES.place(asm, args[0]) if op == "tra" else 0x80 | PAGES.places[asm.value(args[0]) % 64]]
    value = asm.value(args[0])
    if op == "lax":
        return [0x40 | ~value & 0x0F]
    if op == "adx" and value:
        return [0x60 | ~value & 0x0F]
    if op == "tl":
        return [0x30 | value]
    if op == "tdin":
        return [0x04 | value & 3]
    return [FILES[op] | value] if op in FILES else None


def assemble(asm, op, args):
    return assemble_with(PLAIN, asm, op, args)
