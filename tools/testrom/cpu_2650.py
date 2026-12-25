# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""Signetics' 2650, for asm.py, with the register or condition as the first argument: `lodi r1,5`, `loda r0,table,r2`,
`stra r0,buffer,r3+`, `bcta un,loop`, `bdrr r1,loop`. An address with `*` before it is indirect."""
import re

ALU = {"lod": 0x00, "eor": 0x20, "and": 0x40, "ior": 0x60, "add": 0x80, "sub": 0xA0, "str": 0xC0, "com": 0xE0}
PLAIN = {"nop": 0xC0, "halt": 0x40, "lpsu": 0x92, "lpsl": 0x93, "spsu": 0x12, "spsl": 0x13}
STATUS = {"cpsu": 0x74, "cpsl": 0x75, "ppsu": 0x76, "ppsl": 0x77, "tpsu": 0xB4, "tpsl": 0xB5}
ONE = {"dar": 0x94, "rrr": 0x50, "rrl": 0xD0, "redc": 0x30, "redd": 0x70, "wrtc": 0xB0, "wrtd": 0xF0}
TWO = {"rede": 0x54, "wrte": 0xD4, "tmi": 0xF4}
RELATIVE = {"bctr": 0x18, "bstr": 0x38, "bcfr": 0x98, "bsfr": 0xB8, "brnr": 0x58, "bsnr": 0x78, "birr": 0xD8, "bdrr": 0xF8}
ABSOLUTE = {"bcta": 0x1C, "bsta": 0x3C, "bcfa": 0x9C, "bsfa": 0xBC, "brna": 0x5C, "bsna": 0x7C, "bira": 0xDC, "bdra": 0xFC}
RETURNS = {"retc": 0x14, "rete": 0x34}
CONDITIONS = {"eq": 0, "gt": 1, "lt": 2, "un": 3}


def register(text):
    m = re.fullmatch(r"r([0-3])", text, re.I)
    return int(m.group(1)) if m else None


def indirect(text):
    text = text.strip()
    return (0x80, text[1:]) if text.startswith("*") else (0, text)


def relative(asm, text):
    flag, text = indirect(text)
    offset = asm.value(text) - (asm.pc + 2)
    if asm.passno == 2 and not -64 <= offset <= 63:
        raise SystemExit(f"${asm.pc:04X}: {text} is {offset} bytes away")
    return flag | (offset & 0x7F)


def assemble(asm, op, args):
    if op in PLAIN and not args:
        return [PLAIN[op]]
    if op in STATUS and len(args) == 1:
        return [STATUS[op], asm.byte(args[0])]
    if op in ("zbrr", "zbsr") and len(args) == 1:
        flag, text = indirect(args[0])
        return [0x9B if op == "zbrr" else 0xBB, flag | (asm.value(text) & 0x7F)]
    if not args:
        return None
    first = args[0].lower()
    if op in RETURNS and len(args) == 1 and first in CONDITIONS:
        return [RETURNS[op] | CONDITIONS[first]]
    r = register(first)
    if op in ONE and len(args) == 1 and r is not None:
        return [ONE[op] | r]
    if op in TWO and len(args) == 2 and r is not None:
        return [TWO[op] | r, asm.byte(args[1])]
    if op in RELATIVE or op in ABSOLUTE:
        low = op in ("bctr", "bstr", "bcfr", "bsfr", "bcta", "bsta", "bcfa", "bsfa")
        field = CONDITIONS.get(first) if low else r
        if field is None or len(args) != 2 or (field == 3 and op in ("bcfr", "bsfr", "bcfa", "bsfa")):
            return None
        if op in RELATIVE:
            return [RELATIVE[op] | field, relative(asm, args[1])]
        flag, text = indirect(args[1])
        w = asm.word(text) & 0x7FFF
        return [ABSOLUTE[op] | field, flag | w >> 8, w & 0xFF]
    base, mode = ALU.get(op[:3]), op[3:]
    if base is None or r is None or mode not in ("z", "i", "r", "a"):
        return None
    if mode == "z":
        return [base | r] if len(args) == 1 and (op, r) not in (("strz", 0), ("andz", 0)) else None
    if len(args) == 2 and mode == "i" and op != "stri":
        return [base | 0x04 | r, asm.byte(args[1])]
    if len(args) == 2 and mode == "r":
        return [base | 0x08 | r, relative(asm, args[1])]
    if mode != "a" or len(args) not in (2, 3):
        return None
    flag, text = indirect(args[1])
    w = asm.word(text)
    control = 0
    if len(args) == 3:  # indexed: the register named is the index, and the other operand is R0
        m = re.fullmatch(r"r([0-3])([+-]?)", args[2], re.I)
        if not m or r != 0:
            return None
        r = int(m.group(1))
        control = {"+": 0x20, "-": 0x40, "": 0x60}[m.group(2)]
    if asm.passno == 2 and (w ^ asm.pc) & 0x6000:
        raise SystemExit(f"${asm.pc:04X}: {text} is in another page")
    return [base | 0x0C | r, flag | control | (w >> 8 & 0x1F), w & 0xFF]
