# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""Texas Instruments' TMS1000 with its standard instructions, for asm.py; use --scattered. `br` and `call` stay in their
page."""
from shift_counter import Pages


def following(place):
    high, second = place >> 5 & 1, place >> 4 & 1
    bit = 1 if place == 0x1F else 0 if place == 0x3F else int(high == second)
    return (place << 1 | bit) & 0x3F


PAGES = Pages(64, following)
scatter = PAGES.scatter

PLAIN = {
    "comx": 0x00, "a8aac": 0x01, "ynea": 0x02, "tam": 0x03, "tamza": 0x04, "a10aac": 0x05, "a6aac": 0x06, "dan": 0x07,
    "tka": 0x08, "knez": 0x09, "tdo": 0x0A, "clo": 0x0B, "rstr": 0x0C, "setr": 0x0D, "ia": 0x0E, "retn": 0x0F,
    "tamiy": 0x20, "tma": 0x21, "tmy": 0x22, "tya": 0x23, "tay": 0x24, "amaac": 0x25, "mnez": 0x26, "saman": 0x27,
    "imac": 0x28, "alem": 0x29, "dman": 0x2A, "iyc": 0x2B, "dyn": 0x2C, "cpaiz": 0x2D, "xma": 0x2E, "cla": 0x2F,
}
# with a constant: the opcode and the constant's bits, which are the other way round
CONSTANT = {"ldp": (0x10, 4), "sbit": (0x30, 2), "rbit": (0x34, 2), "tbit1": (0x38, 2), "ldx": (0x3C, 2),
            "tcy": (0x40, 4), "ynec": (0x50, 4), "tcmiy": (0x60, 4), "alec": (0x70, 4)}


def assemble_with(plain, constant, asm, op, args):
    if op in plain and not args:
        return [plain[op]]
    if len(args) != 1:
        return None
    if op in ("br", "call"):
        return [(0x80 if op == "br" else 0xC0) | PAGES.place(asm, args[0])]
    if op not in constant:
        return None
    code, bits = constant[op]
    value = asm.byte(args[0])
    if value >> bits:
        raise ValueError(f"{args[0]} has more than {bits} bits")
    return [code | int(f"{value:0{bits}b}"[::-1], 2)]


def assemble(asm, op, args):
    return assemble_with(PLAIN, CONSTANT, asm, op, args)
