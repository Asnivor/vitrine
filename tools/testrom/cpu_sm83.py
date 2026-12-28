# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""The Game Boy's SM83, for asm.py. Memory is in square brackets: ld a,[hl+]; ldh [$40],a; ldh a,[c]."""
import re

R8 = {"b": 0, "c": 1, "d": 2, "e": 3, "h": 4, "l": 5, "[hl]": 6, "a": 7}
RP = {"bc": 0, "de": 1, "hl": 2, "sp": 3}
RP_AF = {"bc": 0, "de": 1, "hl": 2, "af": 3}
POINTERS = {"[bc]": 0, "[de]": 1, "[hl+]": 2, "[hl-]": 3}
CC = {"nz": 0, "z": 1, "nc": 2, "c": 3}
ALU = {"add": 0, "adc": 1, "sub": 2, "sbc": 3, "and": 4, "xor": 5, "or": 6, "cp": 7}
ROT = {"rlc": 0, "rrc": 1, "rl": 2, "rr": 3, "sla": 4, "sra": 5, "swap": 6, "srl": 7}
BIT = {"bit": 0x40, "res": 0x80, "set": 0xC0}
PLAIN = {
    "nop": [0x00], "rlca": [0x07], "rrca": [0x0F], "stop": [0x10, 0x00], "rla": [0x17], "rra": [0x1F], "daa": [0x27],
    "cpl": [0x2F], "scf": [0x37], "ccf": [0x3F], "halt": [0x76], "ret": [0xC9], "reti": [0xD9], "di": [0xF3],
    "ei": [0xFB],
}


def in_brackets(s):
    return s.startswith("[") and s.endswith("]")


def assemble(asm, op, args):
    a = [re.sub(r"\s+", "", x.lower()) if not re.search(r"['\"]", x) else x for x in args]
    n = len(a)

    def word(index, inner=False):
        text = args[index].strip()
        v = asm.word(text[1:-1] if inner else text)
        return [v & 0xFF, v >> 8]

    if n == 0:
        return PLAIN.get(op)
    if op in ALU:
        if op == "add" and n == 2 and a[0] == "hl" and a[1] in RP:
            return [0x09 | RP[a[1]] << 4]
        if op == "add" and n == 2 and a[0] == "sp":
            return [0xE8, asm.byte(args[1], signed=True)]
        if n == 2 and a[0] == "a":
            a, args, n = a[1:], args[1:], 1
        if n != 1:
            return None
        if a[0] in R8:
            return [0x80 | ALU[op] << 3 | R8[a[0]]]
        return [0xC6 | ALU[op] << 3, asm.byte(args[0])]
    if op in ROT and n == 1 and a[0] in R8:
        return [0xCB, ROT[op] << 3 | R8[a[0]]]
    if op in BIT and n == 2 and a[1] in R8:
        return [0xCB, BIT[op] | asm.value(args[0]) << 3 | R8[a[1]]]
    if op in ("inc", "dec") and n == 1:
        if a[0] in R8:
            return [(0x04 if op == "inc" else 0x05) | R8[a[0]] << 3]
        if a[0] in RP:
            return [(0x03 if op == "inc" else 0x0B) | RP[a[0]] << 4]
        return None
    if op in ("push", "pop") and a[0] in RP_AF:
        return [(0xC5 if op == "push" else 0xC1) | RP_AF[a[0]] << 4]
    if op == "rst":
        return [0xC7 | asm.value(args[0]) & 0x38]
    if op == "ret" and a[0] in CC:
        return [0xC0 | CC[a[0]] << 3]
    if op == "jp" and a[0] == "hl":
        return [0xE9]
    if op in ("jp", "call", "jr"):
        plain, conditional = {"jp": (0xC3, 0xC2), "call": (0xCD, 0xC4), "jr": (0x18, 0x20)}[op]
        code = plain if n == 1 else conditional | CC[a[0]] << 3
        return [code] + ([asm.relative(args[-1], 2)] if op == "jr" else word(n - 1))
    if op == "ldh" and n == 2:
        if a == ["[c]", "a"]:
            return [0xE2]
        if a == ["a", "[c]"]:
            return [0xF2]
        if a[1] == "a" and in_brackets(a[0]):
            return [0xE0, asm.value(args[0].strip()[1:-1]) & 0xFF]
        if a[0] == "a" and in_brackets(a[1]):
            return [0xF0, asm.value(args[1].strip()[1:-1]) & 0xFF]
        return None
    if op != "ld" or n != 2:
        return None
    x, y = a
    if x in R8 and y in R8:
        return None if x == y == "[hl]" else [0x40 | R8[x] << 3 | R8[y]]
    if x in POINTERS and y == "a":
        return [0x02 | POINTERS[x] << 4]
    if x == "a" and y in POINTERS:
        return [0x0A | POINTERS[y] << 4]
    if (x, y) == ("sp", "hl"):
        return [0xF9]
    if x == "hl" and re.match(r"sp[+-]", y):
        return [0xF8, asm.byte("0" + args[1].strip()[2:], signed=True)]
    if x in RP and not in_brackets(y):
        return [0x01 | RP[x] << 4] + word(1)
    if in_brackets(x) and x not in R8:
        code = {"a": 0xEA, "sp": 0x08}.get(y)
        return None if code is None else [code] + word(0, inner=True)
    if x == "a" and in_brackets(y):
        return [0xFA] + word(1, inner=True)
    if x in R8:
        return [0x06 | R8[x] << 3, asm.byte(args[1])]
    return None
