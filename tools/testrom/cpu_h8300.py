# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""Hitachi's H8/300, for asm.py. The source comes first, as Hitachi writes it: `mov.w #$1234, r0`, `add.b r1l, r2h`.

Memory is `@r1`, `@r1+`, `@-r1`, `@(8, r1)` or `@$1234`; `@$FFB7:8` is the short form for the last page, which the
instructions on single bits need too. The flags are `ccr`.
"""
import re

SUMS = ["add", "addx", "cmp", "subx", "or", "xor", "and", "mov"]
BYTES = {"add": 0x08, "addx": 0x0E, "cmp": 0x1C, "subx": 0x1E, "or": 0x14, "xor": 0x15, "and": 0x16, "mov": 0x0C,
         "sub": 0x18}
WORDS = {"add": 0x09, "mov": 0x0D, "sub": 0x19, "cmp": 0x1D}
UNARY = {"inc": 0x0A00, "dec": 0x1A00, "daa": 0x0F00, "das": 0x1F00, "not": 0x1700, "neg": 0x1780, "shll": 0x1000,
         "shal": 0x1080, "shlr": 0x1100, "shar": 0x1180, "rotxl": 0x1200, "rotl": 0x1280, "rotxr": 0x1300,
         "rotr": 0x1380}
CONDITIONS = "bra brn bhi bls bcc bcs bne beq bvc bvs bpl bmi bge blt bgt ble".split()
BITS = {"bset": 0x70, "bnot": 0x71, "bclr": 0x72, "btst": 0x73, "bor": 0x74, "bxor": 0x75, "band": 0x76, "bld": 0x77,
        "bst": 0x67}
FLAGS = {"orc": 0x04, "xorc": 0x05, "andc": 0x06, "ldc": 0x07}
PLAIN = {"nop": [0, 0], "sleep": [1, 0], "rts": [0x54, 0x70], "rte": [0x56, 0x70], "eepmov": [0x7B, 0x5C, 0x59, 0x8F]}


def register(text):
    """0 to 7 are the high halves, 8 to 15 the low ones."""
    m = re.match(r"r([0-7])([hl])$", text, re.I)
    return int(m[1]) + (8 if m[2].lower() == "l" else 0) if m else None


def pair(text):
    m = re.match(r"r([0-7])$", text, re.I)
    return int(m[1]) if m else 7 if text.lower() == "sp" else None


def wide(asm, text):
    value = asm.word(text)
    return [value >> 8, value & 0xFF]


def short(asm, text):
    """The low byte of an address in the last page."""
    value = asm.word(text.removesuffix(":8"))
    if asm.passno == 2 and value >> 8 != 0xFF:
        raise ValueError(f"{text} isn't in the last page")
    return value & 0xFF


def move(asm, data, place, store, word):
    """`data` is a register's number, `place` starts with @."""
    code, high = 0x68 | word, 0x80 if store else 0
    where = place[1:].strip()
    if m := re.match(r"(-?)(r[0-7]|sp)(\+?)$", where, re.I):
        if m[1] or m[3]:
            if (m[1] == "-") != store or (m[1] and m[3]):
                return None
            code += 4
        return [code, high | pair(m[2]) << 4 | data]
    if m := re.match(r"\((.+),\s*(r[0-7]|sp)\)$", where, re.I):
        return [code + 6, high | pair(m[2]) << 4 | data, *wide(asm, m[1])]
    if where.endswith(":8"):
        return None if word else [(0x30 if store else 0x20) | data, short(asm, where)]
    return [code + 2, high | data, *wide(asm, where)]


def one_bit(asm, op, number, place):
    inverted = op.startswith("bi")
    code = BITS["b" + op[2:] if inverted else op]
    if number.startswith("#"):
        second = (asm.byte(number[1:]) & 7 | (8 if inverted else 0)) << 4
    elif code < 0x74 and code >= 0x70 and register(number) is not None:
        code, second = code - 0x10, register(number) << 4
    else:
        return None
    if register(place) is not None:
        return [code, second | register(place)]
    writes = op in ("bset", "bnot", "bclr", "bst", "bist")
    if place.endswith(":8"):
        return [0x7E | writes, short(asm, place[1:]), code, second]
    if place.startswith("@") and pair(place[1:]) is not None:
        return [0x7C | writes, pair(place[1:]) << 4, code, second]
    return None


def jump(asm, op, target):
    code = 0x59 if op == "jmp" else 0x5D
    if target.startswith("@@"):
        return [code + 2, asm.byte(target[2:])]
    if target.startswith("@") and pair(target[1:]) is not None:
        return [code, pair(target[1:]) << 4]
    return [code + 1, 0, *wide(asm, target)]


def assemble(asm, op, args):
    args = [arg.strip() for arg in args]
    name, _, size = op.partition(".")
    if op in PLAIN and not args:
        return PLAIN[op]
    if op in CONDITIONS and len(args) == 1:
        return [0x40 | CONDITIONS.index(op), asm.relative(args[0], 2)]
    if op == "bsr" and len(args) == 1:
        return [0x55, asm.relative(args[0], 2)]
    if op in ("jmp", "jsr") and len(args) == 1:
        return jump(asm, op, args[0])
    if op in UNARY and len(args) == 1 and register(args[0]) is not None:
        return [UNARY[op] >> 8, UNARY[op] & 0xFF | register(args[0])]
    if op in ("push", "pop") and len(args) == 1 and pair(args[0]) is not None:
        return [0x6D, (0xF0 if op == "push" else 0x70) | pair(args[0])]
    if len(args) != 2:
        return None
    first, second = args
    if op == "stc" and first.lower() == "ccr" and register(second) is not None:
        return [0x02, register(second)]
    if op in FLAGS and second.lower() == "ccr":
        if first.startswith("#"):
            return [FLAGS[op], asm.byte(first[1:])]
        return [0x03, register(first)] if op == "ldc" and register(first) is not None else None
    if op in BITS or op in ("bior", "bixor", "biand", "bild", "bist"):
        return one_bit(asm, op, first, second)
    if op in ("adds", "subs") and pair(second) is not None:
        return [0x0B if op == "adds" else 0x1B, (asm.byte(first[1:]) - 1) << 7 | pair(second)]
    if op in ("mulxu", "divxu") and register(first) is not None and pair(second) is not None:
        return [0x50 if op == "mulxu" else 0x51, register(first) << 4 | pair(second)]
    if size not in ("", "b", "w"):
        return None
    word = size == "w"
    find = pair if word else register
    table = WORDS if word else BYTES
    if name == "mov" and first.startswith("@") and find(second) is not None:
        return move(asm, find(second), first, False, word)
    if name == "mov" and second.startswith("@") and find(first) is not None:
        return move(asm, find(first), second, True, word)
    if first.startswith("#") and find(second) is not None:
        if word:
            return [0x79, pair(second), *wide(asm, first[1:])] if name == "mov" else None
        return [0x80 + (SUMS.index(name) << 4) | register(second), asm.byte(first[1:])] if name in SUMS else None
    if name in table and find(first) is not None and find(second) is not None:
        return [table[name], find(first) << 4 | find(second)]
    return None
