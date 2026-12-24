# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""The Motorola 6800's instructions, for asm.py, with Motorola's names: ldaa, stab, asla, `ldaa 5,x`. An address known
to be below 256 is taken from page zero where the instruction can; write `abs:` before it for the long form. Names used
before they are defined are always long."""
from cpu_6502 import known

# On an accumulator: A's immediate form. Direct is 10h further, indexed 20h, extended 30h, and B 40h.
ACCUMULATOR = {"sub": 0x80, "cmp": 0x81, "sbc": 0x82, "and": 0x84, "bit": 0x85, "lda": 0x86, "sta": 0x87, "eor": 0x88,
               "adc": 0x89, "ora": 0x8A, "add": 0x8B}
WORD = {"cpx": 0x8C, "lds": 0x8E, "sts": 0x8F, "ldx": 0xCE, "stx": 0xCF, "jsr": 0x8D}
STORES = ("sta", "sts", "stx", "jsr")  # no immediate form
# On an accumulator (40h, 50h) or memory (60h indexed, 70h extended).
ONE = {"neg": 0x0, "com": 0x3, "lsr": 0x4, "ror": 0x6, "asr": 0x7, "asl": 0x8, "rol": 0x9, "dec": 0xA, "inc": 0xC,
       "tst": 0xD, "jmp": 0xE, "clr": 0xF}
PLAIN = {
    "nop": 0x01, "tap": 0x06, "tpa": 0x07, "inx": 0x08, "dex": 0x09, "clv": 0x0A, "sev": 0x0B, "clc": 0x0C,
    "sec": 0x0D, "cli": 0x0E, "sei": 0x0F, "sba": 0x10, "cba": 0x11, "tab": 0x16, "tba": 0x17, "daa": 0x19,
    "aba": 0x1B, "tsx": 0x30, "ins": 0x31, "pula": 0x32, "pulb": 0x33, "des": 0x34, "txs": 0x35, "psha": 0x36,
    "pshb": 0x37, "rts": 0x39, "rti": 0x3B, "wai": 0x3E, "swi": 0x3F,
}
BRANCH = {"bra": 0x20, "bhi": 0x22, "bls": 0x23, "bcc": 0x24, "bcs": 0x25, "bne": 0x26, "beq": 0x27, "bvc": 0x28,
          "bvs": 0x29, "bpl": 0x2A, "bmi": 0x2B, "bge": 0x2C, "blt": 0x2D, "bgt": 0x2E, "ble": 0x2F, "bsr": 0x8D}

LONG = {}  # (address) -> the first pass's choice of a long address, which the second keeps


def address(asm, args, direct, indexed, extended):
    """The code for an address in memory; `direct` is None where there is no such form."""
    if len(args) == 2:
        return [indexed, asm.byte(args[0])] if args[1].lower() == "x" else None
    text = args[0]
    long = text.lower().startswith("abs:")
    if long:
        text = text[4:]
    if asm.passno == 1:
        LONG[asm.pc] = long or not known(asm, text) or not 0 <= asm.value(text) <= 0xFF
    if direct is not None and not LONG[asm.pc]:
        return [direct, asm.byte(text)]
    w = asm.word(text)
    return [extended, w >> 8, w & 0xFF]


def assemble(asm, op, args):
    if op in PLAIN and not args:
        return [PLAIN[op]]
    if op in BRANCH and len(args) == 1:
        return [BRANCH[op], asm.relative(args[0], 2)]
    if op[:-1] in ONE and op[-1] in "ab" and op[:-1] != "jmp" and not args:
        return [(0x40 if op[-1] == "a" else 0x50) | ONE[op[:-1]]]
    if not args or len(args) > 2:
        return None
    if op in ONE:
        return address(asm, args, None, 0x60 | ONE[op], 0x70 | ONE[op])
    if op in WORD:
        name, base = op, WORD[op]
    elif op[:-1] in ACCUMULATOR and op[-1] in "ab":
        name, base = op[:-1], ACCUMULATOR[op[:-1]] | (0x40 if op[-1] == "b" else 0)
    else:
        return None
    if args[0].startswith("#"):
        if name in STORES or len(args) != 1:
            return None
        if op in WORD:
            w = asm.word(args[0][1:])
            return [base, w >> 8, w & 0xFF]
        return [base, asm.byte(args[0][1:])]
    return address(asm, args, None if op == "jsr" else base + 0x10, base + 0x20, base + 0x30)
