# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""The Motorola 6801's and 6803's instructions, for asm.py: the 6800's (cpu_6800.py) and those that they add; and what
Hitachi adds in the HD6301: `aim #1,$20`, `tim #1,0,x`, xgdx and slp."""
import cpu_6800
from cpu_6800 import address
from cpu_6502 import known

PLAIN = {"lsrd": 0x04, "asld": 0x05, "lsld": 0x05, "xgdx": 0x18, "slp": 0x1A, "pulx": 0x38, "abx": 0x3A, "pshx": 0x3C,
         "mul": 0x3D}
DOUBLE = {"subd": 0x83, "addd": 0xC3, "ldd": 0xCC, "std": 0xCD}
BITS = {"aim": 0x1, "oim": 0x2, "eim": 0x5, "tim": 0xB}  # indexed at 60h, direct at 70h


def assemble(asm, op, args):
    if op in PLAIN and not args:
        return [PLAIN[op]]
    if op == "brn" and len(args) == 1:
        return [0x21, asm.relative(args[0], 2)]
    if op in BITS and args and args[0].startswith("#"):
        code = address(asm, args[1:], 0x70 | BITS[op], 0x60 | BITS[op], None)
        return code and [code[0], asm.byte(args[0][1:]), *code[1:]]
    if op in DOUBLE and args:
        base = DOUBLE[op]
        if args[0].startswith("#"):
            w = asm.word(args[0][1:])
            return None if op == "std" else [base, w >> 8, w & 0xFF]
        return address(asm, args, base + 0x10, base + 0x20, base + 0x30)
    if op == "jsr" and len(args) == 1 and known(asm, args[0]):
        return address(asm, args, 0x9D, 0xAD, 0xBD)
    return cpu_6800.assemble(asm, op, args)
