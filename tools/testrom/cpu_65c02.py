# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""The 65C02's documented instructions, for asm.py: the 6502's (cpu_6502.py), and the new ones, with the WDC chip's wai
and stp. Without the instructions for single bits (rmb, smb, bbr, bbs)."""
import re

import cpu_6502
from cpu_6502 import GROUP1

NEW = {
    "stz": {"zp": 0x64, "zpx": 0x74, "abs": 0x9C, "abx": 0x9E},
    "trb": {"zp": 0x14, "abs": 0x1C},
    "tsb": {"zp": 0x04, "abs": 0x0C},
}
PLAIN = {"phy": 0x5A, "ply": 0x7A, "phx": 0xDA, "plx": 0xFA, "wai": 0xCB, "stp": 0xDB}
cpu_6502.OTHERS.update(NEW)
cpu_6502.OTHERS["bit"].update({"imm": 0x89, "zpx": 0x34, "abx": 0x3C})
cpu_6502.OTHERS["inc"]["acc"] = 0x1A
cpu_6502.OTHERS["dec"]["acc"] = 0x3A


def assemble(asm, op, args):
    if op in PLAIN and not args:
        return [PLAIN[op]]
    if op == "bra" and len(args) == 1:
        return [0x80, asm.relative(args[0], 2)]
    if op in GROUP1 and len(args) == 1:
        if re.match(r"\([^,]*\)$", args[0]):
            return [GROUP1[op] | 0x12, asm.byte(args[0][1:-1])]
    if op == "jmp" and len(args) == 1:
        m = re.match(r"\((.*),\s*x\s*\)$", args[0], re.I)
        if m:
            word = asm.word(m.group(1))
            return [0x7C, word & 0xFF, word >> 8]
    return cpu_6502.assemble(asm, op, args)
