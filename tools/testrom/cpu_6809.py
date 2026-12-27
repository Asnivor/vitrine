# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""The Motorola 6809's instructions, for asm.py, with Motorola's names. An address known to be below 256 is taken from
page zero (the direct page must be 0); write `abs:` before it for the long form. Names used before they are defined are
always long. Indexed: `,x` `5,x` `a,x` `,x+` `,x++` `,-x` `,--x`, and any of them but `,x+` and `,-x` in [ ]."""
import re

from cpu_6502 import known

# (opcode with its prefix) of the immediate form; direct is 10h further, indexed 20h, extended 30h.
MEMORY = {
    "suba": 0x80, "cmpa": 0x81, "sbca": 0x82, "anda": 0x84, "bita": 0x85, "lda": 0x86, "sta": 0x87, "eora": 0x88,
    "adca": 0x89, "ora": 0x8A, "adda": 0x8B, "jsr": 0x8D,
    "subb": 0xC0, "cmpb": 0xC1, "sbcb": 0xC2, "andb": 0xC4, "bitb": 0xC5, "ldb": 0xC6, "stb": 0xC7, "eorb": 0xC8,
    "adcb": 0xC9, "orb": 0xCA, "addb": 0xCB,
}
MEMORY_WORD = {
    "subd": 0x83, "cmpx": 0x8C, "ldx": 0x8E, "stx": 0x8F, "addd": 0xC3, "ldd": 0xCC, "std": 0xCD, "ldu": 0xCE,
    "stu": 0xCF, "cmpd": 0x1083, "cmpy": 0x108C, "ldy": 0x108E, "sty": 0x108F, "lds": 0x10CE, "sts": 0x10CF,
    "cmpu": 0x1183, "cmps": 0x118C,
}
STORES = ("sta", "stb", "std", "stx", "sty", "stu", "sts", "jsr")  # no immediate form
# On an accumulator (40h, 50h) or memory (direct 00h, indexed 60h, extended 70h).
ONE = {"neg": 0x0, "com": 0x3, "lsr": 0x4, "ror": 0x6, "asr": 0x7, "asl": 0x8, "rol": 0x9, "dec": 0xA, "inc": 0xC,
       "tst": 0xD, "jmp": 0xE, "clr": 0xF}
PLAIN = {"nop": 0x12, "sync": 0x13, "daa": 0x19, "sex": 0x1D, "rts": 0x39, "abx": 0x3A, "rti": 0x3B, "mul": 0x3D,
         "swi": 0x3F}
BRANCH = {"bra": 0x20, "brn": 0x21, "bhi": 0x22, "bls": 0x23, "bcc": 0x24, "bcs": 0x25, "bne": 0x26, "beq": 0x27, "bvc": 0x28,
          "bvs": 0x29, "bpl": 0x2A, "bmi": 0x2B, "bge": 0x2C, "blt": 0x2D, "bgt": 0x2E, "ble": 0x2F, "bsr": 0x8D}
LEA = {"leax": 0x30, "leay": 0x31, "leas": 0x32, "leau": 0x33}
CONDITIONS = {"orcc": 0x1A, "andcc": 0x1C, "cwai": 0x3C}
STACK = {"pshs": 0x34, "puls": 0x35, "pshu": 0x36, "pulu": 0x37}
PUSHED = {"cc": 0x01, "a": 0x02, "b": 0x04, "d": 0x06, "dp": 0x08, "x": 0x10, "y": 0x20, "u": 0x40, "s": 0x40,
          "pc": 0x80}
PAIR = {"tfr": 0x1F, "exg": 0x1E}
PAIRED = {"d": 0, "x": 1, "y": 2, "u": 3, "s": 4, "pc": 5, "a": 8, "b": 9, "cc": 10, "dp": 11}
INDEX = {"x": 0x00, "y": 0x20, "u": 0x40, "s": 0x60}
STEPS = {"r+": 0x80, "r++": 0x81, "-r": 0x82, "--r": 0x83}
BY_ACCUMULATOR = {"b": 0x85, "a": 0x86, "d": 0x8B}

SHORT = {}  # (address) -> the first pass's choice of an operand's size, which the second keeps


def choose(asm, text, sizes):
    """The first of `sizes` (name, lowest, highest) that the value fits, or None: as the first pass found it."""
    if asm.passno == 1:
        SHORT[asm.pc] = None
        if known(asm, text):
            v = asm.value(text)
            SHORT[asm.pc] = next((name for name, low, high in sizes if low <= v <= high), None)
    return SHORT[asm.pc]


def prefixed(code):
    return [code >> 8, code & 0xFF] if code > 0xFF else [code]


def indexed(asm, args):
    """The bytes behind the opcode, or None."""
    indirect = 0
    if args[0].startswith("[") and args[-1].endswith("]"):
        args = [a.strip() for a in ",".join(args)[1:-1].split(",")]
        indirect = 0x10
        if len(args) == 1:
            w = asm.word(args[0])
            return [0x9F, w >> 8, w & 0xFF]
    if len(args) != 2:
        return None
    offset, register = args[0], args[1].lower()
    name = register.strip("+-")
    if name not in INDEX:
        return None
    base = INDEX[name]
    if register != name:
        step = STEPS.get(register.replace(name, "r"))
        return [step | base | indirect] if step is not None and offset == "" else None
    if offset == "":
        return [0x84 | base | indirect]
    if offset.lower() in BY_ACCUMULATOR:
        return [BY_ACCUMULATOR[offset.lower()] | base | indirect]
    size = choose(asm, offset, [("five", -16, 15), ("byte", -128, 127)])
    if size == "five" and not indirect:
        return [base | (asm.value(offset) & 0x1F)]
    if size is not None:
        return [0x88 | base | indirect, asm.byte(offset, signed=True)]
    w = asm.word(offset)
    return [0x89 | base | indirect, w >> 8, w & 0xFF]


def address(asm, args, direct, by_index, extended):
    if len(args) == 2 or args[0].startswith("["):
        rest = indexed(asm, args)
        return None if rest is None else prefixed(by_index) + rest
    text = args[0]
    long = text.lower().startswith("abs:")
    if long:
        text = text[4:]
    if choose(asm, text, [("byte", 0, 255)]) and not long:
        return prefixed(direct) + [asm.byte(text)]
    w = asm.word(text)
    if not long and w < 256 and known(asm, text):
        # with the direct page elsewhere, the long form is another place
        raise ValueError(f"{text} is defined after it is used: define it first, or write abs: before it")
    return prefixed(extended) + [w >> 8, w & 0xFF]


def assemble(asm, op, args):
    if op in PLAIN and not args:
        return [PLAIN[op]]
    if op in BRANCH and len(args) == 1:
        return [BRANCH[op], asm.relative(args[0], 2)]
    if op[:1] == "l" and op[1:] in BRANCH and len(args) == 1:
        code = {"lbra": [0x16], "lbsr": [0x17]}.get(op, [0x10, BRANCH[op[1:]]])
        v = (asm.value(args[0]) - (asm.pc + len(code) + 2)) & 0xFFFF
        return code + [v >> 8, v & 0xFF]
    if op in STACK and args:
        masks = [PUSHED.get(a.lower()) for a in args]
        return None if None in masks else [STACK[op], sum(set(masks))]
    if op in PAIR and len(args) == 2:
        both = [PAIRED.get(a.lower()) for a in args]
        return None if None in both else [PAIR[op], both[0] << 4 | both[1]]
    if op[:-1] in ONE and op[-1:] in ("a", "b") and op[:-1] != "jmp" and not args:
        return [(0x40 if op[-1] == "a" else 0x50) | ONE[op[:-1]]]
    if not args or len(args) > 2:
        return None
    if op in CONDITIONS and args[0].startswith("#"):
        return [CONDITIONS[op], asm.byte(args[0][1:])]
    if op in LEA:
        rest = indexed(asm, args)
        return None if rest is None else [LEA[op]] + rest
    if op in ONE:
        return address(asm, args, ONE[op], 0x60 | ONE[op], 0x70 | ONE[op])
    base = MEMORY.get(op, MEMORY_WORD.get(op))
    if base is None:
        return None
    if args[0].startswith("#"):
        if op in STORES or len(args) != 1:
            return None
        if op in MEMORY_WORD:
            w = asm.word(args[0][1:])
            return prefixed(base) + [w >> 8, w & 0xFF]
        return prefixed(base) + [asm.byte(args[0][1:])]
    return address(asm, args, base + 0x10, base + 0x20, base + 0x30)
