# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""NEC's uCOM-4 family, for asm.py, with NEC's mnemonics. The program counter's upper three bits don't count on, so code
that runs from one of the 256-byte fields into the next needs a `jmp`. `jcp` stays in its 64 bytes, and `czp` calls one
of the first sixteen places that are a multiple of four."""

PLAIN = {
    "nop": 0x00, "di": 0x01, "s": 0x02, "tit": 0x03, "tc": 0x04, "ttm": 0x05, "daa": 0x06, "tal": 0x07, "ad": 0x08,
    "ads": 0x09, "das": 0x0A, "clc": 0x0B, "cm": 0x0C, "inc": 0x0D, "op": 0x0E, "dec": 0x0F, "cma": 0x10, "cia": 0x11,
    "tla": 0x12, "ded": 0x13, "exl": 0x18, "adc": 0x19, "xc": 0x1A, "stc": 0x1B, "inm": 0x1D, "dem": 0x1F, "x": 0x28,
    "xd": 0x2C, "rar": 0x30, "ei": 0x31, "ip": 0x32, "ind": 0x33, "l": 0x38, "xi": 0x3C, "ia": 0x40, "jpa": 0x41,
    "taz": 0x42, "taw": 0x43, "oe": 0x44, "tly": 0x46, "thx": 0x47, "rt": 0x48, "rts": 0x49, "xaz": 0x4A, "xaw": 0x4B,
    "xls": 0x4C, "xhr": 0x4D, "xly": 0x4E, "xhx": 0x4F, "cla": 0x90,
}
BITS = {"fbf": 0x20, "tab": 0x24, "xm": 0x28, "xmd": 0x2C, "cmb": 0x34, "lm": 0x38, "xmi": 0x3C, "tpb": 0x50, "tpa": 0x54,
        "tmb": 0x58, "fbt": 0x5C, "rpb": 0x60, "reb": 0x64, "rmb": 0x68, "rfb": 0x6C, "spb": 0x70, "seb": 0x74, "smb": 0x78,
        "sfb": 0x7C}
OPERAND = {"stm": (0x14, 0x3F), "ldi": (0x15, 0xFF), "cli": (0x16, 0xF), "ci": (0x17, 0xF), "ocd": (0x1E, 0xFF)}


def assemble(asm, op, args):
    if not args:
        return [PLAIN[op]] if op in PLAIN else None
    if len(args) != 1:
        return None
    value = asm.value(args[0])
    if op in BITS and 0 <= value < 4:
        return [BITS[op] | value]
    if op in ("li", "ldz") and 0 <= value < 16:
        return [(0x90 if op == "li" else 0x80) | value]
    if op in OPERAND and 0 <= value <= OPERAND[op][1]:
        return [OPERAND[op][0], value | (0xC0 if op in ("cli", "ci") else 0)]
    if op in ("jmp", "cal"):
        return [(0xA0 if op == "jmp" else 0xA8) | value >> 8 & 7, value & 0xFF]
    if op == "jcp":
        if asm.passno == 2 and value >> 6 != (asm.pc + 1) >> 6:
            raise ValueError(f"{args[0]} isn't in these 64 bytes")
        return [0xC0 | value & 0x3F]
    if op == "czp":
        if asm.passno == 2 and (value & 3 or value > 0x3C):
            raise ValueError(f"{args[0]} can't be called by czp")
        return [0xB0 | value >> 2 & 0xF]
    return None
