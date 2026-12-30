# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""Hudson HuC6280 additions to the CMOS 6502 for Vitrine test cards."""
import re

import cpu_65c02
from cpu_6502 import known

PLAIN = {"sxy": 0x02, "sax": 0x22, "say": 0x42, "csl": 0x54, "cla": 0x62,
         "clx": 0x82, "cly": 0xC2, "csh": 0xD4, "set": 0xF4}
IMMEDIATE = {"st0": 0x03, "st1": 0x13, "st2": 0x23, "tma": 0x43, "tam": 0x53}
BLOCK = {"tii": 0x73, "tdd": 0xC3, "tin": 0xD3, "tia": 0xE3, "tai": 0xF3}


def assemble(asm, op, args):
    if op in ("wai", "stp"):
        return None
    if op in PLAIN and not args:
        return [PLAIN[op]]
    if op in IMMEDIATE and len(args) == 1 and args[0].startswith("#"):
        return [IMMEDIATE[op], asm.byte(args[0][1:])]
    if op == "bsr" and len(args) == 1:
        return [0x44, asm.relative(args[0], 2)]
    if op in BLOCK and len(args) == 3:
        result = [BLOCK[op]]
        for arg in args:
            value = asm.word(arg)
            result.extend([value & 255, value >> 8])
        return result
    match = re.fullmatch(r"(rmb|smb|bbr|bbs)([0-7])", op)
    if match:
        base = {"rmb": 7, "smb": 0x87, "bbr": 15, "bbs": 0x8F}[match[1]]
        branch = op.startswith("b")
        if len(args) == 1 + branch:
            code = [base + 16 * int(match[2]), asm.byte(args[0])]
            return code + [asm.relative(args[1], 3)] if branch else code
    if op == "tst" and len(args) in (2, 3) and args[0].startswith("#"):
        if len(args) == 3 and args[2].lower() != "x":
            return None
        address = args[1].removeprefix("abs:")
        value = asm.word(address)
        if asm.passno == 1:
            cpu_65c02.cpu_6502.LONG[asm.pc] = address != args[1] or not known(asm, address) or value > 255
        wide = cpu_65c02.cpu_6502.LONG[asm.pc]
        code = 0x83 + 32 * (len(args) - 2) + 16 * wide
        return [code, asm.byte(args[0][1:]), value & 255] + ([value >> 8] if wide else [])
    return cpu_65c02.assemble(asm, op, args)
