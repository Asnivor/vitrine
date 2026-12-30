# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""Sanyo's LC86000 series, for asm.py. The words are Sanyo's.

A constant is `#value`, a place in the data's space a plain expression from 0 to $1FF, and `@r0` to `@r3` a place by a
pointer: the last two reach the registers at $100 and up. A bit comes after its place: `set1 $14E, 2`.
"""

WITH_PLACE = {"ld": 0x00, "st": 0x10, "mov": 0x20, "be": 0x30, "bne": 0x40, "dbnz": 0x50, "inc": 0x60, "dec": 0x70,
              "add": 0x80, "addc": 0x90, "sub": 0xA0, "subc": 0xB0, "xch": 0xC0, "or": 0xD0, "and": 0xE0, "xor": 0xF0}
PLAIN = {"nop": 0x00, "mul": 0x30, "div": 0x40, "ldf": 0x50, "stf": 0x51, "ret": 0xA0, "reti": 0xB0, "ror": 0xC0,
         "ldc": 0xC1, "rorc": 0xD0, "rol": 0xE0, "rolc": 0xF0}
NEAR = {"br": 0x01, "bz": 0x80, "bnz": 0x90}
WITH_BIT = {"bpc": 0x48, "bp": 0x68, "bn": 0x88, "not1": 0xA8, "clr1": 0xC8, "set1": 0xE8}
SUMS = ("add", "addc", "sub", "subc", "or", "and", "xor")


def place(asm, text):
    value = asm.value(text)
    if asm.passno == 2 and not 0 <= value < 0x200:
        raise ValueError(f"{text} = {value} is no place in the data's space")
    return value & 0x1FF


def with_place(asm, op, args):
    base = WITH_PLACE[op]
    if op == "mov":
        if len(args) != 2 or not args[0].startswith("#"):
            return None
        args = [args[1], args[0]]
    if not args:
        return None
    if args[0].startswith("#"):
        value = asm.byte(args[0][1:])
        if op in SUMS and len(args) == 1:
            return [base | 1, value]
        return [base | 1, value, asm.relative(args[1], 3)] if op in ("be", "bne") and len(args) == 2 else None
    if args[0].lower() in ("@r0", "@r1", "@r2", "@r3"):
        code = [base | 4 | int(args[0][2])]
    else:
        where = place(asm, args[0])
        code = [base | 2 | where >> 8, where & 0xFF]
    rest = args[1:]
    if op == "mov" or (op in ("be", "bne") and len(code) == 1):
        if not rest or not rest[0].startswith("#"):
            return None
        code.append(asm.byte(rest[0][1:]))
        rest = rest[1:]
    if op in ("be", "bne", "dbnz"):
        return code + [asm.relative(rest[0], len(code) + 1)] if len(rest) == 1 else None
    return code if not rest else None


def assemble(asm, op, args):
    if op in PLAIN and not args:
        return [PLAIN[op]]
    if op in NEAR and len(args) == 1:
        return [NEAR[op], asm.relative(args[0], 2)]
    if op in ("callf", "jmpf") and len(args) == 1:
        target = asm.word(args[0])
        return [0x20 if op == "callf" else 0x21, target >> 8, target & 0xFF]
    if op in ("callr", "brf") and len(args) == 1:
        offset = (asm.word(args[0]) - asm.pc - 2) & 0xFFFF
        return [0x10 if op == "callr" else 0x11, offset & 0xFF, offset >> 8]
    if op in ("call", "jmp") and len(args) == 1:
        target = asm.word(args[0])
        if asm.passno == 2 and (target ^ (asm.pc + 2)) & 0xF000:
            raise ValueError(f"{args[0]} is in another 4K")
        return [(0x08 if op == "call" else 0x28) | target >> 7 & 0x10 | target >> 8 & 7, target & 0xFF]
    if op in ("push", "pop") and len(args) == 1:
        where = place(asm, args[0])
        return [(0x60 if op == "push" else 0x70) | where >> 8, where & 0xFF]
    if op in WITH_BIT and len(args) == (3 if op in ("bpc", "bp", "bn") else 2):
        where = place(asm, args[0])
        code = [WITH_BIT[op] | where >> 4 & 0x10 | asm.value(args[1]) & 7, where & 0xFF]
        return code + [asm.relative(args[2], 3)] if len(args) == 3 else code
    return with_place(asm, op, args) if op in WITH_PLACE else None
