# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""Motorola's 6805 and 68HC05, the instructions that Vitrine's test ROMs use, for asm.py. Addresses are a byte long, but
for jmp, jsr and anything after a >."""

INHERENT = {
    "lsra": 0x44, "rora": 0x46, "lsla": 0x48, "rola": 0x49, "deca": 0x4A, "inca": 0x4C, "tsta": 0x4D, "clra": 0x4F,
    "coma": 0x43, "nega": 0x40, "asra": 0x47, "asrx": 0x57, "lsrx": 0x54, "lslx": 0x58, "rorx": 0x56, "rolx": 0x59, "comx": 0x53, "negx": 0x50, "swi": 0x83, "decx": 0x5A, "incx": 0x5C, "tstx": 0x5D, "clrx": 0x5F, "tax": 0x97, "txa": 0x9F,
    "clc": 0x98, "sec": 0x99, "cli": 0x9A, "sei": 0x9B, "nop": 0x9D, "rts": 0x81, "rti": 0x80, "rsp": 0x9C,
}
MEMORY = {"neg": 0x30, "asr": 0x37, "com": 0x33, "lsr": 0x34, "ror": 0x36, "lsl": 0x38, "rol": 0x39, "dec": 0x3A, "inc": 0x3C, "tst": 0x3D, "clr": 0x3F}
BRANCHES = {
    "brn": 0x21, "bhcc": 0x28, "bhcs": 0x29, "bmc": 0x2C, "bms": 0x2D, "bil": 0x2E, "bih": 0x2F,
    "bra": 0x20, "bhi": 0x22, "bls": 0x23, "bcc": 0x24, "bcs": 0x25, "bne": 0x26, "beq": 0x27, "bpl": 0x2A, "bmi": 0x2B,
    "bsr": 0xAD,
}
# with a value after a #; an address of a byte is $10 on, one of a word $20
VALUES = {
    "sub": 0xA0, "cmp": 0xA1, "sbc": 0xA2, "cpx": 0xA3, "and": 0xA4, "bit": 0xA5, "lda": 0xA6, "eor": 0xA8, "adc": 0xA9,
    "ora": 0xAA, "add": 0xAB, "ldx": 0xAE, "sta": 0xA7, "stx": 0xAF, "jmp": 0xAC, "jsr": 0xAD,
}


def assemble(asm, op, args):
    if op in INHERENT and not args:
        return [INHERENT[op]]
    if op in ("bset", "bclr") and len(args) == 2:
        return [(0x10 if op == "bset" else 0x11) + 2 * int(args[0]), asm.byte(args[1])]
    if op in ("brset", "brclr") and len(args) == 3:
        return [(0 if op == "brset" else 1) + 2 * int(args[0]), asm.byte(args[1]), asm.relative(args[2], 3)]
    if len(args) == 2 and args[1].lower() == "x":  # ",x", "table,x", ">table,x"
        a = args[0]
        if op in MEMORY:
            return [MEMORY[op] + 0x40] if not a else [MEMORY[op] + 0x30, asm.byte(a)]
        if op not in VALUES:
            return None
        if not a:
            return [VALUES[op] + 0x50]
        v = asm.value(a.lstrip(">"))
        if a.startswith(">") or v > 0xFF or v < 0:
            return [VALUES[op] + 0x30, v >> 8 & 0xFF, v & 0xFF]
        return [VALUES[op] + 0x40, v]
    if len(args) != 1:
        return None
    a = args[0]
    if op in MEMORY:
        return [MEMORY[op], asm.byte(a)]
    if op in BRANCHES:
        return [BRANCHES[op], asm.relative(a, 2)]
    if op not in VALUES:
        return None
    if a.startswith("#"):
        return None if op in ("sta", "stx", "jmp", "jsr") else [VALUES[op], asm.byte(a[1:])]
    if a.startswith(">") or op in ("jmp", "jsr"):
        v = asm.value(a.lstrip(">"))
        return [VALUES[op] + 0x20, v >> 8 & 0xFF, v & 0xFF]
    return [VALUES[op] + 0x10, asm.byte(a)]
