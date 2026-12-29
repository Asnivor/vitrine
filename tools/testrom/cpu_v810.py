# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""NEC's V810, for asm.py, with the instructions that the Virtual Boy adds. The operands come in NEC's order, the target last.

`mov #value, r1` puts any 32-bit value into a register with movhi and movea (eight bytes); `mov 5, r1` is the
instruction itself. Memory is `ld.w 4[r1], r2` and `st.w r2, 4[r1]`. `long` puts 32-bit values down. r3 to r5 are also
sp, gp and tp, and r31 is lp. `call label` is jal, `ret` is jmp [lp].
"""
import re
import sys

REGISTERS = {"sp": 3, "gp": 4, "tp": 5, "lp": 31, **{f"r{i}": i for i in range(32)}}
SYSTEM = {"eipc": 0, "eipsw": 1, "fepc": 2, "fepsw": 3, "ecr": 4, "psw": 5, "pir": 6, "tkcw": 7, "chcw": 24, "adtre": 25}
TWO = {"mov": 0x00, "add": 0x01, "sub": 0x02, "cmp": 0x03, "shl": 0x04, "shr": 0x05, "sar": 0x07, "mul": 0x08, "div": 0x09,
       "mulu": 0x0A, "divu": 0x0B, "or": 0x0C, "and": 0x0D, "xor": 0x0E, "not": 0x0F}
SHORT = {"mov": 0x10, "add": 0x11, "cmp": 0x13, "shl": 0x14, "shr": 0x15, "sar": 0x17}
PLAIN = {"cli": 0x16, "reti": 0x19, "halt": 0x1A, "sei": 0x1E}
STRINGS = {"sch0bsu": 0, "sch0bsd": 1, "sch1bsu": 2, "sch1bsd": 3, "orbsu": 8, "andbsu": 9, "xorbsu": 10, "movbsu": 11,
           "ornbsu": 12, "andnbsu": 13, "xornbsu": 14, "notbsu": 15}
VALUES = {"movea": 0x28, "addi": 0x29, "ori": 0x2C, "andi": 0x2D, "xori": 0x2E, "movhi": 0x2F}
LOADS = {"ld.b": 0x30, "ld.h": 0x31, "ld.w": 0x33, "in.b": 0x38, "in.h": 0x39, "caxi": 0x3A, "in.w": 0x3B}
STORES = {"st.b": 0x34, "st.h": 0x35, "st.w": 0x37, "out.b": 0x3C, "out.h": 0x3D, "out.w": 0x3F}
FLOATS = {"cmpf.s": 0, "cvt.ws": 2, "cvt.sw": 3, "addf.s": 4, "subf.s": 5, "mulf.s": 6, "divf.s": 7, "xb": 8, "xh": 9,
          "rev": 10, "trnc.sw": 11, "mpyhw": 12}
CONDITIONS = ["v", "l", "e", "nh", "n", "r", "lt", "le", "nv", "nl", "ne", "h", "p", None, "ge", "gt"]
OTHER_NAMES = {"bz": 2, "bnz": 10, "bc": 1, "bnc": 9}


def bad(asm, text):
    return sys.modules[type(asm).__module__].AsmError(text)  # asm.py is the main program, so it can't be imported


def halves(*values):
    return [byte for value in values for byte in (value & 0xFF, value >> 8 & 0xFF)]


def register(text):
    return REGISTERS.get(text.strip().lower())


def need(asm, text):
    number = register(text)
    if number is None:
        raise bad(asm, f"{text!r} isn't a register")
    return number


def form(operation, target, low):
    return operation << 10 | target << 5 | low & 31


def limited(asm, value, low, high):
    if asm.passno > 1 and not low <= value <= high:
        raise bad(asm, f"{value} doesn't fit")
    return value


def memory(asm, text):
    match = re.fullmatch(r"(.*)\[\s*(\w+)\s*\]", text.strip())
    if not match:
        raise bad(asm, f"{text!r} isn't memory")
    offset = asm.value(match.group(1)) if match.group(1).strip() else 0
    return limited(asm, offset, -0x8000, 0x7FFF) & 0xFFFF, need(asm, match.group(2))


def assemble(asm, op, args):
    op = op.lower()
    if op == "nop":
        return halves(0)
    if op == "ret":
        return halves(form(0x06, 0, 31))
    if op == "long":
        return [byte for value in args for byte in halves(asm.value(value), asm.value(value) >> 16)]
    if op in PLAIN:
        return halves(form(PLAIN[op], 0, 0))
    if op in STRINGS:
        return halves(form(0x1F, 0, STRINGS[op]))
    if op == "trap":
        return halves(form(0x18, 0, limited(asm, asm.value(args[0]), 0, 31)))
    if op == "jmp":
        return halves(form(0x06, 0, need(asm, args[0].strip("[] "))))
    if op in ("jr", "jal", "call"):
        distance = asm.value(args[0]) - asm.pc
        return halves((0x2A if op == "jr" else 0x2B) << 10 | distance >> 16 & 0x3FF, distance)
    if op == "ldsr":
        return halves(form(0x1C, need(asm, args[0]), SYSTEM[args[1].strip().lower()]))
    if op == "stsr":
        return halves(form(0x1D, need(asm, args[1]), SYSTEM[args[0].strip().lower()]))
    if op == "setf":
        return halves(form(0x12, need(asm, args[1]), CONDITIONS.index(args[0].strip().lower())))
    which = OTHER_NAMES.get(op)
    if which is None and op[0] == "b" and op[1:] in CONDITIONS:
        which = CONDITIONS.index(op[1:])
    if which is not None:
        distance = limited(asm, asm.value(args[0]) - asm.pc, -256, 254)
        return halves(0x8000 | which << 9 | distance & 0x1FE)
    if op in FLOATS:
        target = need(asm, args[-1])
        source = need(asm, args[0]) if len(args) > 1 else 0
        return halves(form(0x3E, target, source), FLOATS[op] << 10)
    if op in VALUES:
        value = asm.value(args[0]) & 0xFFFF
        return halves(form(VALUES[op], need(asm, args[2]), need(asm, args[1])), value)
    if op in LOADS:
        offset, base = memory(asm, args[0])
        return halves(form(LOADS[op], need(asm, args[1]), base), offset)
    if op in STORES:
        offset, base = memory(asm, args[1])
        return halves(form(STORES[op], need(asm, args[0]), base), offset)
    if op == "mov" and args[0].startswith("#"):
        value, target = asm.value(args[0][1:]) & 0xFFFFFFFF, need(asm, args[1])
        upper = (value + 0x8000) >> 16 & 0xFFFF  # movea takes its half with a sign
        return halves(form(0x2F, target, 0), upper, form(0x28, target, target), value)
    if op in TWO:
        target = need(asm, args[1])
        source = register(args[0])
        if source is not None:
            return halves(form(TWO[op], target, source))
        if op in SHORT:
            low = 0 if op[0] == "s" else -16
            return halves(form(SHORT[op], target, limited(asm, asm.value(args[0]), low, low + 31)))
    return None
