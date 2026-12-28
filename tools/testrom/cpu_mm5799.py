# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""National's MM5799, for asm.py; use --scattered and --size $800. Memory is written row,digit. `go` stays in its page, and
from the last one, page $7C0, leads to the one before. `call` reaches the last one; `lg` and `lgcall` reach all. `ldf`
takes the pins to set and what they get. The file leaves out the addresses $200 to $3FF, which the chip doesn't have."""
from shift_counter import Pages


def following(place):
    feed = ((place & 0x3E) == 0) ^ ((place >> 1 ^ place) & 1)
    return place >> 1 | feed << 5


PAGES = Pages(64, following)
PLAIN = {
    "nop": 0x00, "hxbr": 0x01, "add": 0x02, "sc": 0x03, "tir": 0x05, "dspa": 0x10, "dsps": 0x11, "ad": 0x12, "tkb": 0x15,
    "comp": 0x20, "axo": 0x21, "sub": 0x22, "rsc": 0x23, "btd": 0x25, "0ta": 0x30, "hxa": 0x31, "tam": 0x32, "read": 0x34,
    "tin": 0x35, "ret": 0x40, "rets": 0x41, "bta": 0x43, "tc": 0x4D, "atb": 0x50,
}
ON_DIGIT = {"mta": 0x06, "exc": 0x07, "excm": 0x08, "excp": 0x09}
SET_BIT, CLEAR_BIT = [0x49, 0x4E, 0x4F, 0x4A], [0x48, 0x4C, 0x4B, 0x42]


def assemble(asm, op, args):
    if op in PLAIN and not args:
        return [PLAIN[op]]
    if op in ("go", "call"):
        if op == "go":
            to = asm.value(args[0])
            if asm.pc >= 0x780 and to >> 6 == 0x780 >> 6:  # from the last page too
                return [0xC0 | PAGES.places[to & 63]]
            return [0xC0 | PAGES.place(asm, args[0])]
        to = asm.value(args[0])
        if asm.passno == 2 and to >> 6 != 0x7C0 >> 6:
            raise ValueError(f"a call can't reach {args[0]}")
        return [0x80 | PAGES.places[to & 63]]
    if op in ("lg", "lgcall"):
        to = asm.value(args[0])
        return [0x60 | ~(to >> 7) & 15, (to & 0x40) << 1 | (0x40 if op == "lg" else 0) | PAGES.places[to & 63]]
    if op == "lb":
        row, digit = (asm.value(a) for a in args)
        if digit < 11 and digit not in (0,):
            raise ValueError("LB knows the digits 0 and 11 to 15; use lbl")
        return [(row & 3) << 4 | (10 if digit == 0 else digit)]
    if op == "lbl":
        return [0x13, (asm.value(args[0]) & 7) << 4 | asm.value(args[1]) & 15]
    if op == "ldf":
        pins, high = (asm.value(a) for a in args)
        code = 0
        for pin in range(4):
            code |= (pins >> pin & 1) << pin * 2 + 1 | (high >> pin & 1) << pin * 2
        return [0x33, ~code & 0xFF]
    if op in ON_DIGIT:
        return [ON_DIGIT[op] | (asm.value(args[0]) & 3) << 4 if args else ON_DIGIT[op]]
    if op in ("adx", "lm"):
        return [(0x50 if op == "adx" else 0x70) | asm.value(args[0]) & 15]
    if op == "tf":
        return [(asm.value(args[0]) - 1) << 4 | 4]
    if op in ("sm", "rsm", "tm"):
        bit = asm.value(args[0])
        return [0x44 | bit if op == "tm" else (SET_BIT if op == "sm" else CLEAR_BIT)[bit]]
    return None


def scatter(rom):
    placed = PAGES.scatter(rom)
    return placed[:0x200] + placed[0x400:0x800]
