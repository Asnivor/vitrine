# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""General Instrument's CP1610, for asm.py. Addresses are of words, and `db` and `dw` put a word each. The operands stand
as General Instrument has them, the target last: `mvii #5,r1`, `mvi@ r4,r0`, `mvo r0,buffer`, `jsr r5,routine`,
`swap r0,2`, `bext yes,1`. `sdbd` belongs to the instruction after it, whose immediate operand is then two words:
`mvid #$1234,r1` puts both."""
import re

ADDRESSES_WORDS = True

PLAIN = {"hlt": 0x000, "sdbd": 0x001, "eis": 0x002, "dis": 0x003, "tci": 0x005, "clrc": 0x006, "setc": 0x007,
         "nop": 0x034, "sin": 0x036}
ONE = {"incr": 0x008, "decr": 0x010, "comr": 0x018, "negr": 0x020, "adcr": 0x028, "gswd": 0x030, "rswd": 0x038}
SHIFTS = {"swap": 0x040, "sll": 0x048, "rlc": 0x050, "sllc": 0x058, "slr": 0x060, "sar": 0x068, "rrc": 0x070,
          "sarc": 0x078}
BRANCHES = {"b": 0, "bc": 1, "bov": 2, "bpl": 3, "beq": 4, "blt": 5, "ble": 6, "busc": 7,
            "nopp": 8, "bnc": 9, "bnov": 10, "bmi": 11, "bneq": 12, "bge": 13, "bgt": 14, "besc": 15}
OPERATIONS = {"mvi": 0x280, "add": 0x2C0, "sub": 0x300, "cmp": 0x340, "and": 0x380, "xor": 0x3C0}
BETWEEN = {"movr": 0x080, "addr": 0x0C0, "subr": 0x100, "cmpr": 0x140, "andr": 0x180, "xorr": 0x1C0}
JUMPS = {"": 0, "e": 1, "d": 2}


def register(text, most=7):
    m = re.fullmatch(r"r([0-7])|(sp)|(pc)", text, re.I)
    if not m:
        return None
    r = int(m.group(1)) if m.group(1) else 6 if m.group(2) else 7
    return r if r <= most else None


def jump(asm, link, text, interrupts):
    target = asm.word(text)
    return [0x004, (link - 4) << 8 | (target >> 8 & 0xFC) | interrupts, target & 0x3FF]


def immediate(asm, text):
    return asm.word(text[1:]) if text.startswith("#") else None


def assemble(asm, op, args):
    if op in PLAIN and not args:
        return [PLAIN[op]]
    if op in ("j", "je", "jd") and len(args) == 1:
        return jump(asm, 7, args[0], JUMPS[op[1:]])
    if op in ("jsr", "jsre", "jsrd") and len(args) == 2:
        r = register(args[0])
        return jump(asm, r, args[1], JUMPS[op[3:]]) if r in (4, 5, 6) else None
    if op in BRANCHES and len(args) == 1 or op == "bext" and len(args) == 2:
        condition = BRANCHES[op] if op != "bext" else 0x10 | asm.value(args[1]) & 15
        offset = asm.value(args[0]) - (asm.pc + 2)
        return [0x200 | condition, offset] if offset >= 0 else [0x220 | condition, ~offset]
    if not args:
        return None
    first = register(args[0])
    if op in SHIFTS and first is not None and first < 4 and args[1:] in ([], ["2"]):
        return [SHIFTS[op] | first | (4 if len(args) == 2 else 0)]
    if len(args) == 1 and first is not None:
        if op in ONE:
            return [ONE[op] | first] if op != "gswd" or first < 4 else None
        if op in ("tstr", "clrr"):
            return [(0x080 if op == "tstr" else 0x1C0) | first << 3 | first]
        if op == "jr":
            return [0x087 | first << 3]
        if op in ("pshr", "pulr"):
            return [(0x270 if op == "pshr" else 0x2B0) | first]
        return None
    if len(args) != 2:
        return None
    second = register(args[1])
    if op in BETWEEN and None not in (first, second):
        return [BETWEEN[op] | first << 3 | second]
    if op == "mvo" and first is not None:
        return [0x240 | first, asm.word(args[1])]
    if op == "mvo@" and first is not None and second:
        return [0x240 | second << 3 | first]
    base, mode = OPERATIONS.get(op[:3]), op[3:]
    if base is None or second is None:
        return None
    if mode == "":
        return [base | second, asm.word(args[0])]
    if mode == "@":
        return [base | first << 3 | second] if first else None
    value = immediate(asm, args[0])
    if value is not None and mode == "i":
        return [base | 0x38 | second, value]
    if value is not None and mode == "d":
        return [0x001, base | 0x38 | second, value & 0xFF, value >> 8]
    return None
