# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""The Z80's documented instructions, for asm.py."""
import re

R8 = {"b": 0, "c": 1, "d": 2, "e": 3, "h": 4, "l": 5, "(hl)": 6, "a": 7}
RP = {"bc": 0, "de": 1, "hl": 2, "sp": 3}
RP_AF = {"bc": 0, "de": 1, "hl": 2, "af": 3}
CC = {"nz": 0, "z": 1, "nc": 2, "c": 3, "po": 4, "pe": 5, "p": 6, "m": 7}
ALU = {"add": 0, "adc": 1, "sub": 2, "sbc": 3, "and": 4, "xor": 5, "or": 6, "cp": 7}
ROT = {"rlc": 0, "rrc": 1, "rl": 2, "rr": 3, "sla": 4, "sra": 5, "srl": 7}
BIT = {"bit": 0x40, "res": 0x80, "set": 0xC0}
PLAIN = {
    "nop": [0x00], "rlca": [0x07], "rrca": [0x0F], "rla": [0x17], "rra": [0x1F], "daa": [0x27], "cpl": [0x2F],
    "scf": [0x37], "ccf": [0x3F], "halt": [0x76], "exx": [0xD9], "di": [0xF3], "ei": [0xFB],
    "neg": [0xED, 0x44], "retn": [0xED, 0x45], "reti": [0xED, 0x4D], "rrd": [0xED, 0x67], "rld": [0xED, 0x6F],
    "ldi": [0xED, 0xA0], "cpi": [0xED, 0xA1], "ini": [0xED, 0xA2], "outi": [0xED, 0xA3],
    "ldd": [0xED, 0xA8], "cpd": [0xED, 0xA9], "ind": [0xED, 0xAA], "outd": [0xED, 0xAB],
    "ldir": [0xED, 0xB0], "cpir": [0xED, 0xB1], "inir": [0xED, 0xB2], "otir": [0xED, 0xB3],
    "lddr": [0xED, 0xB8], "cpdr": [0xED, 0xB9], "indr": [0xED, 0xBA], "otdr": [0xED, 0xBB],
}


def in_brackets(s):
    return s.startswith("(") and s.endswith(")")


def assemble(asm, op, args):
    prefix = []
    disp = None
    low = [re.sub(r"\s+", "", a.lower()) if not re.search(r"['\"]", a) else a for a in args]
    for name, code in (("ix", 0xDD), ("iy", 0xFD)):
        for i, a in enumerate(low):
            if a == name:
                prefix, low[i] = [code], "hl"
            elif a == f"({name})":
                prefix, low[i] = [code], "(hl)"
                disp = None if op == "jp" else 0
            elif a.startswith(f"({name}+") or a.startswith(f"({name}-"):
                inner = args[i].strip()[1:-1].strip()[2:]
                prefix, disp, low[i] = [code], asm.byte("0" + inner, signed=True), "(hl)"
    if prefix and op in ("ex",) and "de" in low:
        return None
    asm.pc += len(prefix)
    try:
        body = encode(asm, op, args, low, disp)
    finally:
        asm.pc -= len(prefix)
    return None if body is None else prefix + body


def encode(asm, op, args, a, disp):
    n = len(a)
    d = [] if disp is None else [disp]
    if n == 0 and op in PLAIN:
        return PLAIN[op]
    if op == "ld" and n == 2:
        x, y = a
        if x in R8 and y in R8 and not (x == "(hl)" and y == "(hl)"):
            return [0x40 | R8[x] << 3 | R8[y]] + d
        special = {("a", "i"): 0x57, ("a", "r"): 0x5F, ("i", "a"): 0x47, ("r", "a"): 0x4F}
        if (x, y) in special:
            return [0xED, special[x, y]]
        if (x, y) == ("sp", "hl"):
            return [0xF9]
        simple = {("(bc)", "a"): 0x02, ("(de)", "a"): 0x12, ("a", "(bc)"): 0x0A, ("a", "(de)"): 0x1A}
        if (x, y) in simple:
            return [simple[x, y]]
        if in_brackets(x) and x not in R8:
            w = asm.word(args[0].strip()[1:-1])
            w = [w & 0xFF, w >> 8]
            if y == "a":
                return [0x32] + w
            if y == "hl":
                return [0x22] + w
            if y in RP:
                return [0xED, 0x43 | RP[y] << 4] + w
            return None
        if in_brackets(y) and y not in R8:
            w = asm.word(args[1].strip()[1:-1])
            w = [w & 0xFF, w >> 8]
            if x == "a":
                return [0x3A] + w
            if x == "hl":
                return [0x2A] + w
            if x in RP:
                return [0xED, 0x4B | RP[x] << 4] + w
            return None
        if x in R8:
            return [0x06 | R8[x] << 3] + d + [asm.byte(args[1])]
        if x in RP:
            w = asm.word(args[1])
            return [0x01 | RP[x] << 4, w & 0xFF, w >> 8]
    if op in ("push", "pop") and n == 1 and a[0] in RP_AF:
        return [(0xC5 if op == "push" else 0xC1) | RP_AF[a[0]] << 4]
    if op == "ex" and n == 2:
        return {("de", "hl"): [0xEB], ("af", "af'"): [0x08], ("(sp)", "hl"): [0xE3]}.get(tuple(a))
    if op in ("inc", "dec") and n == 1:
        step = op == "dec"
        if a[0] in R8:
            return [0x04 | R8[a[0]] << 3 | step] + d
        if a[0] in RP:
            return [0x03 | RP[a[0]] << 4 | step << 3]
    if op in ("add", "adc", "sbc") and n == 2 and a[0] == "hl" and a[1] in RP:
        rp = RP[a[1]] << 4
        return {"add": [0x09 | rp], "adc": [0xED, 0x4A | rp], "sbc": [0xED, 0x42 | rp]}[op]
    if op in ALU:
        if n == 2 and a[0] == "a":
            a, args, n = a[1:], args[1:], 1
        if n == 1:
            if a[0] in R8:
                return [0x80 | ALU[op] << 3 | R8[a[0]]] + d
            return [0xC6 | ALU[op] << 3, asm.byte(args[0])]
    if op in ROT and n == 1 and a[0] in R8:
        return [0xCB] + d + [ROT[op] << 3 | R8[a[0]]]
    if op in BIT and n == 2 and a[1] in R8:
        bit = asm.value(args[0])
        if not 0 <= bit <= 7:
            return None
        return [0xCB] + d + [BIT[op] | bit << 3 | R8[a[1]]]
    if op in ("jp", "call"):
        if op == "jp" and a == ["(hl)"]:
            return [0xE9]
        base = (0xC3, 0xC2) if op == "jp" else (0xCD, 0xC4)
        w = asm.word(args[-1])
        if n == 1:
            return [base[0], w & 0xFF, w >> 8]
        if n == 2 and a[0] in CC:
            return [base[1] | CC[a[0]] << 3, w & 0xFF, w >> 8]
    if op == "jr":
        if n == 1:
            return [0x18, asm.relative(args[0], 2)]
        if n == 2 and CC.get(a[0], 9) < 4:
            return [0x20 | CC[a[0]] << 3, asm.relative(args[1], 2)]
    if op == "djnz" and n == 1:
        return [0x10, asm.relative(args[0], 2)]
    if op == "ret":
        if n == 0:
            return [0xC9]
        if n == 1 and a[0] in CC:
            return [0xC0 | CC[a[0]] << 3]
    if op == "rst" and n == 1:
        return [0xC7 | asm.value(args[0]) & 0x38]
    if op == "im" and n == 1:
        return [0xED, {0: 0x46, 1: 0x56, 2: 0x5E}[asm.value(args[0])]]
    if op == "in" and n == 2:
        if a[1] == "(c)" and a[0] in R8 and a[0] != "(hl)":
            return [0xED, 0x40 | R8[a[0]] << 3]
        if a[0] == "a" and in_brackets(a[1]):
            return [0xDB, asm.byte(args[1].strip()[1:-1])]
    if op == "out" and n == 2:
        if a[0] == "(c)" and a[1] in R8 and a[1] != "(hl)":
            return [0xED, 0x41 | R8[a[1]] << 3]
        if a[1] == "a" and in_brackets(a[0]):
            return [0xD3, asm.byte(args[0].strip()[1:-1])]
    return None
