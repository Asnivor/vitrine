# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""The Texas Instruments TMS9900's instructions, and the TMS9995's four more, for asm.py, with TI's names and order (the
source first). Operands: `r1`, `*r1`, `*r1+`, `@address`, `@address(r1)`. A number is one of asm.py's ($1F, not >1F).
Words are high byte first: `dwbe` for data."""
import re

TWO = {"szc": 0x4000, "szcb": 0x5000, "s": 0x6000, "sb": 0x7000, "c": 0x8000, "cb": 0x9000, "a": 0xA000, "ab": 0xB000,
       "mov": 0xC000, "movb": 0xD000, "soc": 0xE000, "socb": 0xF000}
JUMP = {"jmp": 0x10, "jlt": 0x11, "jle": 0x12, "jeq": 0x13, "jhe": 0x14, "jgt": 0x15, "jne": 0x16, "jnc": 0x17,
        "joc": 0x18, "jno": 0x19, "jl": 0x1A, "jh": 0x1B, "jop": 0x1C}
BIT = {"sbo": 0x1D, "sbz": 0x1E, "tb": 0x1F}
WITH_REGISTER = {"coc": 0x2000, "czc": 0x2400, "xor": 0x2800, "mpy": 0x3800, "div": 0x3C00}
WITH_COUNT = {"ldcr": 0x3000, "stcr": 0x3400, "xop": 0x2C00}  # LDCR and STCR have theirs last too
SHIFT = {"sra": 0x0800, "srl": 0x0900, "sla": 0x0A00, "src": 0x0B00}
ONE = {"divs": 0x0180, "mpys": 0x01C0, "blwp": 0x0400, "b": 0x0440, "x": 0x0480, "clr": 0x04C0, "neg": 0x0500,
       "inv": 0x0540, "inc": 0x0580, "inct": 0x05C0, "dec": 0x0600, "dect": 0x0640, "bl": 0x0680, "swpb": 0x06C0,
       "seto": 0x0700, "abs": 0x0740}
IMMEDIATE = {"li": 0x0200, "ai": 0x0220, "andi": 0x0240, "ori": 0x0260, "ci": 0x0280}
REGISTER = {"stwp": 0x02A0, "stst": 0x02C0, "lst": 0x0080, "lwp": 0x0090}
VALUE = {"lwpi": 0x02E0, "limi": 0x0300}
PLAIN = {"idle": 0x0340, "rset": 0x0360, "rtwp": 0x0380, "ckon": 0x03A0, "ckof": 0x03C0, "lrex": 0x03E0,
         "nop": 0x1000, "rt": 0x045B}

INDIRECT, SYMBOLIC, STEPPING = 0x10, 0x20, 0x30


def register(text):
    m = re.fullmatch(r"r(\d+)", text.strip(), re.I)
    if not m or int(m.group(1)) > 15:
        return None
    return int(m.group(1))


def general(asm, text):
    """An operand's six bits, and the words behind the instruction."""
    text = text.strip()
    if register(text) is not None:
        return register(text), []
    m = re.fullmatch(r"\*\s*(r\d+)(\+?)", text, re.I)
    if m and register(m.group(1)) is not None:
        return (STEPPING if m.group(2) else INDIRECT) | register(m.group(1)), []
    if text.startswith("@"):
        m = re.fullmatch(r"(.*)\((r\d+)\)", text[1:], re.I)
        if m:
            index = register(m.group(2))
            if not index:
                raise ValueError(f"{m.group(2)} can't be an index")
            return SYMBOLIC | index, [asm.word(m.group(1))]
        return SYMBOLIC, [asm.word(text[1:])]
    raise ValueError(f"{text!r} isn't an operand: r1, *r1, *r1+, @address or @address(r1)")


def words(*values):
    return [part for value in values for part in (value >> 8, value & 0xFF)]


def needed(text):
    r = register(text)
    if r is None:
        raise ValueError(f"{text!r} isn't a register")
    return r


def assemble(asm, op, args):
    if asm.pc & 1:
        raise ValueError("an instruction at an odd address")
    count = len(args)
    if op in PLAIN and not count:
        return words(PLAIN[op])
    if op in TWO and count == 2:
        source, behind = general(asm, args[0])
        target, more = general(asm, args[1])
        return words(TWO[op] | target << 6 | source, *behind, *more)
    if op in JUMP and count == 1:
        away = asm.value(args[0]) - (asm.pc + 2)
        if asm.passno == 2 and (away & 1 or not -256 <= away <= 254):
            raise ValueError(f"{args[0]} is {away} bytes away")
        return [JUMP[op], away >> 1 & 0xFF]
    if op in BIT and count == 1:
        return [BIT[op], asm.byte(args[0], signed=True)]
    if op in WITH_REGISTER and count == 2:
        source, behind = general(asm, args[0])
        return words(WITH_REGISTER[op] | needed(args[1]) << 6 | source, *behind)
    if op in WITH_COUNT and count == 2:
        source, behind = general(asm, args[0])
        return words(WITH_COUNT[op] | (asm.value(args[1]) & 15) << 6 | source, *behind)
    if op in SHIFT and count == 2:
        return words(SHIFT[op] | (asm.value(args[1]) & 15) << 4 | needed(args[0]))
    if op in ONE and count == 1:
        source, behind = general(asm, args[0])
        return words(ONE[op] | source, *behind)
    if op in IMMEDIATE and count == 2:
        return words(IMMEDIATE[op] | needed(args[0]), asm.word(args[1]))
    if op in REGISTER and count == 1:
        return words(REGISTER[op] | needed(args[0]))
    if op in VALUE and count == 1:
        return words(VALUE[op], asm.word(args[0]))
    return None
