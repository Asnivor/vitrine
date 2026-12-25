# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""The 32-bit ARM instructions that the test ROMs use, for asm.py: architectures 3 and earlier, little-endian.

Data processing and mul with their conditions and s; b and bl; ldr, str, ldrb and strb with [rn], [rn,#n], [rn,#n]!,
[rn],#n and [rn,rm,lsl #n]; ldm and stm as `ldmia rn!,r0,r1` (the registers without braces); push and pop; mrs, msr,
mrc, mcr and swi. `word` puts 32-bit values down, and `ldi rd,value` loads any value in four instructions.
A register is r0 to r15, sp, lr or pc, and an immediate starts with #.
"""
import re
import sys

CONDITIONS = {"eq": 0, "ne": 1, "cs": 2, "hs": 2, "cc": 3, "lo": 3, "mi": 4, "pl": 5, "vs": 6, "vc": 7, "hi": 8,
              "ls": 9, "ge": 10, "lt": 11, "gt": 12, "le": 13, "al": 14, "": 14}
DATA = {"and": 0, "eor": 1, "sub": 2, "rsb": 3, "add": 4, "adc": 5, "sbc": 6, "rsc": 7, "tst": 8, "teq": 9, "cmp": 10,
        "cmn": 11, "orr": 12, "mov": 13, "bic": 14, "mvn": 15}
COMPARE = ("tst", "teq", "cmp", "cmn")
MOVE = ("mov", "mvn")
SHIFTS = {"lsl": 0, "lsr": 1, "asr": 2, "ror": 3}
BLOCKS = {"ia": (0, 1), "ib": (1, 1), "da": (0, 0), "db": (1, 0)}
NAMES = {"sp": 13, "lr": 14, "pc": 15, **{f"r{i}": i for i in range(16)}}


def bad(asm, text):
    return sys.modules[type(asm).__module__].AsmError(text)  # asm.py is the main program, so it can't be imported


def register(asm, text):
    number = NAMES.get(text.strip().lower())
    if number is None:
        raise bad(asm, f"{text!r} is no register")
    return number


def number(asm, text):
    text = text.strip()
    if not text.startswith("#"):
        raise bad(asm, f"{text!r} isn't an immediate")
    return asm.value(text[1:])


def rotated(value):
    """The twelve bits of an immediate, or None: eight bits turned right by an even number."""
    value &= 0xFFFFFFFF
    for turn in range(0, 32, 2):
        byte = (value << turn | value >> (32 - turn)) & 0xFFFFFFFF
        if byte < 256:
            return turn // 2 << 8 | byte
    return None


def shifted(asm, args):
    """A register, perhaps with `lsl #n` or `lsl rn` after it."""
    code = register(asm, args[0])
    if len(args) == 1:
        return code
    kind, _, amount = args[1].strip().partition(" ")
    if kind.lower() not in SHIFTS or len(args) > 2:
        raise bad(asm, f"{args[1]!r} is no shift")
    code |= SHIFTS[kind.lower()] << 5
    if amount.strip().startswith("#"):
        n = number(asm, amount)
        if not 0 < n < 32 and not (n == 0 and kind.lower() == "lsl"):
            raise bad(asm, f"a shift by {n}")
        return code | n << 7
    return code | 0x10 | register(asm, amount) << 8


def data(asm, name, condition, flags, args):
    code = condition << 28 | DATA[name] << 21 | (1 << 20 if flags or name in COMPARE else 0)
    if name not in COMPARE:
        code |= register(asm, args.pop(0)) << 12
    if name not in MOVE:
        code |= register(asm, args.pop(0)) << 16
    if args[0].strip().startswith("#"):
        value = number(asm, args[0])
        field = rotated(value)
        if field is None:
            if asm.passno == 1:
                field = 0
            else:
                raise bad(asm, f"{args[0]} can't be an immediate")
        return code | 1 << 25 | field
    return code | shifted(asm, args)


def transfer(asm, load, byte, condition, args):
    code = condition << 28 | 1 << 26 | (1 << 20 if load else 0) | (1 << 22 if byte else 0)
    code |= register(asm, args[0]) << 12
    m = re.match(r"\[(.*)\](!?)$", args[1].strip())
    if not m:
        raise bad(asm, f"{args[1]!r} is no address")
    inside = [part.strip() for part in m.group(1).split(",")]
    code |= register(asm, inside[0]) << 16
    offset = args[2:] if len(args) > 2 else inside[1:]
    if len(args) == 2:
        code |= 1 << 24  # before the transfer
        if m.group(2):
            code |= 1 << 21
    if not offset:
        return code | 1 << 23
    if offset[0].startswith("#"):
        value = number(asm, offset[0])
        if abs(value) > 4095:
            raise bad(asm, f"{value} is too far")
        return code | (1 << 23 if value >= 0 else 0) | abs(value)
    return code | 1 << 25 | 1 << 23 | shifted(asm, offset)


def block(asm, load, mode, condition, base, registers):
    before, up = BLOCKS[mode]
    code = condition << 28 | 1 << 27 | before << 24 | up << 23 | (1 << 20 if load else 0)
    if base.strip().endswith("!"):
        code |= 1 << 21
        base = base.strip()[:-1]
    code |= register(asm, base) << 16
    for name in registers:
        code |= 1 << register(asm, name)
    return code


def split(name, bases):
    """`addeqs` as ("add", 0, True), or None."""
    for base in bases:
        if name.startswith(base):
            rest = name[len(base):]
            for flags, middle in ((False, rest), (True, rest[:-1] if rest.endswith("s") else None),
                                  (True, rest[1:] if rest.startswith("s") else None)):
                if middle is not None and middle in CONDITIONS:
                    return base, CONDITIONS[middle], flags
    return None


def branch(asm, link, condition, target):
    distance = asm.value(target) - (asm.pc + 8)
    if asm.passno == 2 and distance % 4:
        raise bad(asm, f"{target} isn't at a word")
    return condition << 28 | 0x0A000000 | (1 << 24 if link else 0) | distance >> 2 & 0xFFFFFF


def one(asm, op, args):
    if op in ("b", "bl") or (op[0] == "b" and op[1:] in CONDITIONS):
        return branch(asm, op == "bl", 14 if op in ("b", "bl") else CONDITIONS[op[1:]], args[0])
    if op.startswith("bl") and op[2:] in CONDITIONS:
        return branch(asm, True, CONDITIONS[op[2:]], args[0])
    found = split(op, DATA)
    if found:
        return data(asm, *found, list(args))
    found = split(op, ("mul",))
    if found:
        rd, rm, rs = (register(asm, a) for a in args)
        if rd == rm:
            raise bad(asm, "mul's first two registers can't be the same")
        return found[1] << 28 | (1 << 20 if found[2] else 0) | rd << 16 | rs << 8 | 0x90 | rm
    m = re.match(r"(ldr|str)(\w\w)??(b?)$", op)
    if m and (m.group(2) or "") in CONDITIONS:
        return transfer(asm, m.group(1) == "ldr", m.group(3) == "b", CONDITIONS[m.group(2) or ""], args)
    m = re.match(r"(ldm|stm)(ia|ib|da|db)$", op)
    if m:
        return block(asm, m.group(1) == "ldm", m.group(2), 14, args[0], args[1:])
    if op == "push":
        return block(asm, False, "db", 14, "sp!", args)
    if op == "pop":
        return block(asm, True, "ia", 14, "sp!", args)
    if op == "mrs":
        return 0xE10F0000 | (1 << 22 if args[1].lower() == "spsr" else 0) | register(asm, args[0]) << 12
    if op == "msr":
        return 0xE129F000 | (1 << 22 if args[0].lower() == "spsr" else 0) | register(asm, args[1])
    if op in ("mrc", "mcr"):  # mcr p15,0,r0,c1,c0,0
        cp, op1, rd, crn, crm = args[:5]
        op2 = asm.value(args[5]) if len(args) > 5 else 0
        return (0xEE000010 | (1 << 20 if op == "mrc" else 0) | asm.value(op1) << 21 | int(crn[1:]) << 16 |
                register(asm, rd) << 12 | int(cp[1:]) << 8 | op2 << 5 | int(crm[1:]))
    if op == "swi":
        return 0xEF000000 | asm.value(args[0]) & 0xFFFFFF
    return None


def assemble(asm, op, args):
    if op == "nop":
        words = [0xE1A00000]
    elif op == "word":
        words = [asm.value(a) & 0xFFFFFFFF for a in args]
    elif op == "ldi":
        rd, value = register(asm, args[0]), asm.value(args[1]) & 0xFFFFFFFF
        words = [0xE3A00000 | rd << 12 | value & 0xFF]
        for turn, place in ((12, 8), (8, 16), (4, 24)):
            words.append(0xE3800000 | rd << 16 | rd << 12 | turn << 8 | value >> place & 0xFF)
    else:
        code = one(asm, op, args)
        if code is None:
            return None
        words = [code]
    if asm.pc % 4:
        raise bad(asm, "not at a word")
    return [word >> place & 0xFF for word in words for place in (0, 8, 16, 24)]
