# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""The Intel 8080's instructions, in Intel's mnemonics, for asm.py."""

REGS = ["b", "c", "d", "e", "h", "l", "m", "a"]
PAIRS = {"b": 0, "d": 1, "h": 2, "sp": 3}
PLAIN = {
    "nop": 0x00, "rlc": 0x07, "rrc": 0x0F, "ral": 0x17, "rar": 0x1F, "daa": 0x27, "cma": 0x2F, "stc": 0x37, "cmc": 0x3F,
    "hlt": 0x76, "ret": 0xC9, "pchl": 0xE9, "sphl": 0xF9, "xchg": 0xEB, "xthl": 0xE3, "di": 0xF3, "ei": 0xFB,
}
CONDITIONS = ["nz", "z", "nc", "c", "po", "pe", "p", "m"]
ALU = ["add", "adc", "sub", "sbb", "ana", "xra", "ora", "cmp"]
IMMEDIATE = ["adi", "aci", "sui", "sbi", "ani", "xri", "ori", "cpi"]
ADDRESS = {"shld": 0x22, "lhld": 0x2A, "sta": 0x32, "lda": 0x3A, "jmp": 0xC3, "call": 0xCD}
PAIR_OPS = {"dad": 0x09, "inx": 0x03, "dcx": 0x0B}


def assemble(asm, op, args):
    low = [a.lower() for a in args]
    if op in PLAIN and not args:
        return [PLAIN[op]]
    if op == "mov" and len(args) == 2 and low[0] in REGS and low[1] in REGS and low != ["m", "m"]:
        return [0x40 | REGS.index(low[0]) << 3 | REGS.index(low[1])]
    if op == "mvi" and len(args) == 2 and low[0] in REGS:
        return [0x06 | REGS.index(low[0]) << 3, asm.byte(args[1])]
    if op == "lxi" and len(args) == 2 and low[0] in PAIRS:
        w = asm.word(args[1])
        return [0x01 | PAIRS[low[0]] << 4, w & 0xFF, w >> 8]
    if len(args) == 1:
        if op in ("inr", "dcr") and low[0] in REGS:
            return [(0x04 if op == "inr" else 0x05) | REGS.index(low[0]) << 3]
        if op in ALU and low[0] in REGS:
            return [0x80 | ALU.index(op) << 3 | REGS.index(low[0])]
        if op in IMMEDIATE:
            return [0xC6 | IMMEDIATE.index(op) << 3, asm.byte(args[0])]
        if op in PAIR_OPS and low[0] in PAIRS:
            return [PAIR_OPS[op] | PAIRS[low[0]] << 4]
        if op in ("ldax", "stax") and low[0] in ("b", "d"):
            return [(0x0A if op == "ldax" else 0x02) | PAIRS[low[0]] << 4]
        if op in ("push", "pop"):
            pairs = {"b": 0, "d": 1, "h": 2, "psw": 3}
            return [(0xC5 if op == "push" else 0xC1) | pairs[low[0]] << 4] if low[0] in pairs else None
        if op in ADDRESS:
            w = asm.word(args[0])
            return [ADDRESS[op], w & 0xFF, w >> 8]
        if op in ("in", "out"):
            return [0xDB if op == "in" else 0xD3, asm.byte(args[0])]
        if op == "rst":
            return [0xC7 | (asm.value(args[0]) & 7) << 3]
    for letter, plain in (("j", 0xC2), ("c", 0xC4)):
        if op[:1] == letter and op[1:] in CONDITIONS and len(args) == 1:
            w = asm.word(args[0])
            return [plain | CONDITIONS.index(op[1:]) << 3, w & 0xFF, w >> 8]
    if op[:1] == "r" and op[1:] in CONDITIONS and not args:
        return [0xC0 | CONDITIONS.index(op[1:]) << 3]
    return None
