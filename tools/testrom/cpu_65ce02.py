# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""The CSG 65CE02 and 4510, for asm.py: the 6502's instructions (cpu_6502.py) and those of the new ones that our test
ROMs use. Long branches are written lbra, lbne and so on; `lda (zp),z` and `lda (d,sp),y` are the new addressing modes.
"""
import re

import cpu_6502

PLAIN = {
    "cle": 0x02, "see": 0x03, "tsy": 0x0B, "inz": 0x1B, "tys": 0x2B, "dez": 0x3B, "neg": 0x42, "asr": 0x43,
    "taz": 0x4B, "phy": 0x5A, "tab": 0x5B, "map": 0x5C, "tza": 0x6B, "ply": 0x7A, "tba": 0x7B, "phx": 0xDA,
    "phz": 0xDB, "eom": 0xEA, "plx": 0xFA, "plz": 0xFB,
}
ACCUMULATOR = {"inc": 0x1A, "dec": 0x3A}
IMMEDIATE = {"ldz": 0xA3, "cpz": 0xC2}
PAGE_ZERO = {"dew": 0xC3, "inw": 0xE3}
ABSOLUTE = {"asw": 0xCB, "row": 0xEB}


def assemble(asm, op, args):
    if op in PLAIN and not args:
        return [PLAIN[op]]
    if op in ACCUMULATOR and len(args) == 1 and args[0].lower() == "a":
        return [ACCUMULATOR[op]]
    if len(args) == 1:
        text = args[0]
        if op == "bra":
            return [0x80, asm.relative(text, 2)]
        if op in ("bsr", "lbra") or (op[0] == "l" and op[1:] in cpu_6502.BRANCH):
            code = {"bsr": 0x63, "lbra": 0x83}.get(op) or cpu_6502.BRANCH[op[1:]] | 0x03
            offset = (asm.value(text) - (asm.pc + 2)) & 0xFFFF  # from the operand's second byte
            return [code, offset & 0xFF, offset >> 8]
        if op in IMMEDIATE and text.startswith("#"):
            return [IMMEDIATE[op], asm.byte(text[1:])]
        if op == "phw" and text.startswith("#"):
            w = asm.word(text[1:])
            return [0xF4, w & 0xFF, w >> 8]
        if op in PAGE_ZERO:
            return [PAGE_ZERO[op], asm.byte(text)]
        if op in ABSOLUTE:
            w = asm.word(text)
            return [ABSOLUTE[op], w & 0xFF, w >> 8]
    if len(args) == 2 and re.match(r"\(.*\)$", args[0]):
        inside, index = args[0][1:-1], args[1].lower()
        if index == "z" and op in cpu_6502.GROUP1:
            return [cpu_6502.GROUP1[op] | 0x12, asm.byte(inside)]
        m = re.match(r"(.*),\s*sp\s*$", inside, re.I)
        if m and index == "y" and op in ("lda", "sta"):
            return [0xE2 if op == "lda" else 0x82, asm.byte(m.group(1))]
    return cpu_6502.assemble(asm, op, args)
