# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""Thumb instructions for the test ROMs, for asm.py. `cpu arm7tdmi` goes on in ARM code.

lsl, lsr and asr with two registers and #n; add and sub with three; mov, cmp, add and sub with #n; the sixteen with two
registers; add, cmp and mov with the upper registers (`addhi`, `cmphi`, `movhi`); bx; ldr rd,label from behind the code;
ldr, str, ldrb, strb, ldrh and strh with [rn,#n], and with [rn,rm] those, ldrsb and ldrsh; push and pop; ldmia and
stmia (`ldmia rn!,r0,r1`); b, its conditions, bl and swi."""
import re

from cpu_arm import CONDITIONS, bad, number, register

ALU = {"and": 0, "eor": 1, "lsl": 2, "lsr": 3, "asr": 4, "adc": 5, "sbc": 6, "ror": 7, "tst": 8, "neg": 9, "cmp": 10,
       "cmn": 11, "orr": 12, "mul": 13, "bic": 14, "mvn": 15}
BYTE = {"mov": 0, "cmp": 1, "add": 2, "sub": 3}
UPPER = {"addhi": 0, "cmphi": 1, "movhi": 2}
BY_REGISTER = {"str": 0, "strh": 1, "strb": 2, "ldrsb": 3, "ldr": 4, "ldrh": 5, "ldrb": 6, "ldrsh": 7}
BY_NUMBER = {"str": (0x6000, 4), "ldr": (0x6800, 4), "strb": (0x7000, 1), "ldrb": (0x7800, 1), "strh": (0x8000, 2),
             "ldrh": (0x8800, 2)}


def low(asm, text):
    index = register(asm, text)
    if index > 7:
        raise bad(asm, f"{text} isn't one of the lower eight")
    return index


def far(asm, target, reach):
    distance = asm.value(target) - (asm.pc + 4)
    if asm.passno == 2 and (distance % 2 or not -reach <= distance < reach):
        raise bad(asm, f"{target} is too far")
    return distance


def transfer(asm, op, args):
    rd = low(asm, args[0])
    m = re.match(r"\[([^,\]]+)(?:,([^\]]+))?\]$", args[1].strip())
    if not m:  # from the constants behind the code
        distance = asm.value(args[1]) - ((asm.pc + 4) & ~3)
        if asm.passno == 2 and (distance % 4 or not 0 <= distance < 1024):
            raise bad(asm, f"{args[1]} is too far")
        return 0x4800 | rd << 8 | distance >> 2 & 0xFF
    rn, offset = low(asm, m.group(1)), (m.group(2) or "#0").strip()
    if not offset.startswith("#"):
        return 0x5000 | BY_REGISTER[op] << 9 | low(asm, offset) << 6 | rn << 3 | rd
    base, size = BY_NUMBER[op]
    value = number(asm, offset)
    if value % size or not 0 <= value // size < 32:
        raise bad(asm, f"{value} is too far")
    return base | value // size << 6 | rn << 3 | rd


def members(asm, names, extra):
    code = 0
    for name in names:
        index = register(asm, name)
        code |= 0x100 if index == extra else 1 << low(asm, name)
    return code


def assemble(asm, op, args):
    code = None
    if op == "nop":
        code = 0x46C0
    elif op == "bl":
        distance = far(asm, args[0], 1 << 22)
        first, second = 0xF000 | distance >> 12 & 0x7FF, 0xF800 | distance >> 1 & 0x7FF
        return [first & 0xFF, first >> 8, second & 0xFF, second >> 8]
    elif op == "bx":
        code = 0x4700 | register(asm, args[0]) << 3
    elif op == "b":
        code = 0xE000 | far(asm, args[0], 1 << 11) >> 1 & 0x7FF
    elif op == "swi":
        code = 0xDF00 | asm.value(args[0]) & 0xFF
    elif op in UPPER:
        rd = register(asm, args[0])
        code = 0x4400 | UPPER[op] << 8 | (rd & 8) << 4 | register(asm, args[1]) << 3 | rd & 7
    elif op in ("push", "pop"):
        code = (0xB400 if op == "push" else 0xBC00) | members(asm, args, 14 if op == "push" else 15)
    elif op in ("stmia", "ldmia"):
        code = (0xC000 if op == "stmia" else 0xC800) | low(asm, args[0].strip().rstrip("!")) << 8 | members(asm, args[1:], -1)
    elif op in BY_REGISTER:
        code = transfer(asm, op, args)
    elif op in ("lsl", "lsr", "asr") and len(args) == 3:
        code = ("lsl", "lsr", "asr").index(op) << 11 | (number(asm, args[2]) & 31) << 6 | low(asm, args[1]) << 3 | low(asm, args[0])
    elif op in ("add", "sub") and len(args) == 3:
        immediate = args[2].strip().startswith("#")
        third = number(asm, args[2]) if immediate else low(asm, args[2])
        code = 0x1800 | (0x400 if immediate else 0) | (0x200 if op == "sub" else 0) | third << 6 | low(asm, args[1]) << 3 | low(asm, args[0])
    elif op in BYTE and args[1].strip().startswith("#"):
        code = 0x2000 | BYTE[op] << 11 | low(asm, args[0]) << 8 | asm.byte(args[1].strip()[1:])
    elif op in ALU:
        code = 0x4000 | ALU[op] << 6 | low(asm, args[1]) << 3 | low(asm, args[0])
    elif op[0] == "b" and op[1:] in CONDITIONS:
        code = 0xD000 | CONDITIONS[op[1:]] << 8 | far(asm, args[0], 1 << 8) >> 1 & 0xFF
    if code is None:
        return None
    if asm.pc % 2:
        raise bad(asm, "not at a halfword")
    return [code & 0xFF, code >> 8]
