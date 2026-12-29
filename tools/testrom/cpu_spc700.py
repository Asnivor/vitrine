# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""The SPC700's instructions, for asm.py, without those for single bits. As Sony writes them: the operand that is written to
comes first, `#` before a value, `!` before an address of two bytes, `[d+x]` and `[d]+y` for a pointer. A plain address is
one of the direct page."""
import re

LITERALS = {"a", "x", "y", "ya", "sp", "psw", "(x)", "(y)", "(x)+"}
# in the order of the upper three bits
OPERATIONS = ["or", "and", "eor", "cmp", "adc", "sbc", "mov"]
SHIFTS = ["asl", "rol", "lsr", "ror", "dec", "inc"]
BRANCHES = {"bpl": 0x10, "bmi": 0x30, "bvc": 0x50, "bvs": 0x70, "bcc": 0x90, "bcs": 0xB0, "bne": 0xD0, "beq": 0xF0,
            "bra": 0x2F}
PLAIN = {"nop": 0x00, "brk": 0x0F, "clrp": 0x20, "setp": 0x40, "clrc": 0x60, "ret": 0x6F, "reti": 0x7F, "setc": 0x80,
         "ei": 0xA0, "di": 0xC0, "clrv": 0xE0, "notc": 0xED, "sleep": 0xEF, "stop": 0xFF}
# d: of the direct page, w: two bytes, #: a value
TABLE = {
    ("push", "psw"): 0x0D, ("push", "a"): 0x2D, ("push", "x"): 0x4D, ("push", "y"): 0x6D,
    ("pop", "psw"): 0x8E, ("pop", "a"): 0xAE, ("pop", "x"): 0xCE, ("pop", "y"): 0xEE,
    ("dec", "x"): 0x1D, ("inc", "x"): 0x3D, ("dec", "y"): 0xDC, ("inc", "y"): 0xFC,
    ("decw", "d"): 0x1A, ("incw", "d"): 0x3A, ("cmpw", "ya", "d"): 0x5A, ("addw", "ya", "d"): 0x7A,
    ("subw", "ya", "d"): 0x9A, ("movw", "ya", "d"): 0xBA, ("movw", "d", "ya"): 0xDA,
    ("cmp", "x", "w"): 0x1E, ("cmp", "x", "d"): 0x3E, ("cmp", "x", "#"): 0xC8,
    ("cmp", "y", "w"): 0x5E, ("cmp", "y", "d"): 0x7E, ("cmp", "y", "#"): 0xAD,
    ("jmp", "w"): 0x5F, ("jmp", "[w+x]"): 0x1F, ("call", "w"): 0x3F, ("pcall", "d"): 0x4F,
    ("tset1", "w"): 0x0E, ("tclr1", "w"): 0x4E,
    ("mov", "x", "a"): 0x5D, ("mov", "a", "x"): 0x7D, ("mov", "x", "sp"): 0x9D, ("mov", "sp", "x"): 0xBD,
    ("mov", "a", "y"): 0xDD, ("mov", "y", "a"): 0xFD, ("mov", "y", "#"): 0x8D, ("mov", "x", "#"): 0xCD,
    ("mov", "d", "#"): 0x8F, ("mov", "d", "d"): 0xFA, ("mov", "(x)+", "a"): 0xAF, ("mov", "a", "(x)+"): 0xBF,
    ("mov", "d", "a"): 0xC4, ("mov", "w", "a"): 0xC5, ("mov", "(x)", "a"): 0xC6, ("mov", "[d+x]", "a"): 0xC7,
    ("mov", "w", "x"): 0xC9, ("mov", "d", "y"): 0xCB, ("mov", "w", "y"): 0xCC, ("mov", "d+x", "a"): 0xD4,
    ("mov", "w+x", "a"): 0xD5, ("mov", "w+y", "a"): 0xD6, ("mov", "[d]+y", "a"): 0xD7, ("mov", "d", "x"): 0xD8,
    ("mov", "d+y", "x"): 0xD9, ("mov", "d+x", "y"): 0xDB, ("mov", "x", "w"): 0xE9, ("mov", "y", "d"): 0xEB,
    ("mov", "y", "w"): 0xEC, ("mov", "x", "d"): 0xF8, ("mov", "x", "d+y"): 0xF9, ("mov", "y", "d+x"): 0xFB,
    ("div", "ya", "x"): 0x9E, ("mul", "ya"): 0xCF, ("xcn", "a"): 0x9F, ("das", "a"): 0xBE, ("daa", "a"): 0xDF,
}
for row, name in enumerate(OPERATIONS):
    base = (row if name != "mov" else 7) << 5
    for shape, code in {"d": 0x04, "w": 0x05, "(x)": 0x06, "[d+x]": 0x07, "#": 0x08, "d+x": 0x14, "w+x": 0x15,
                        "w+y": 0x16, "[d]+y": 0x17}.items():
        TABLE[name, "a", shape] = base | code
    if name != "mov":
        TABLE[name, "d", "d"] = base | 0x09
        TABLE[name, "d", "#"] = base | 0x18
        TABLE[name, "(x)", "(y)"] = base | 0x19
for row, name in enumerate(SHIFTS):
    base = row << 5
    for shape, code in {"d": 0x0B, "w": 0x0C, "d+x": 0x1B, "a": 0x1C}.items():
        TABLE[name, shape] = base | code


def operand(text):
    """Its shape, and the expression in it."""
    low = re.sub(r"\s", "", text.lower())
    if low in LITERALS:
        return low, None
    if low.startswith("#"):
        return "#", text[1:]
    for shape, pattern in (("[w+x]", r"\[\s*!(.*)\+\s*x\s*\]$"), ("[d+x]", r"\[(.*)\+\s*x\s*\]$"),
                           ("[d]+y", r"\[(.*)\]\s*\+\s*y$"), ("w+x", r"!(.*)\+\s*x$"), ("w+y", r"!(.*)\+\s*y$"),
                           ("w", r"!(.*)$"), ("d+x", r"(.*)\+\s*x$"), ("d+y", r"(.*)\+\s*y$")):
        m = re.match(pattern, text, re.I)
        if m:
            return shape, m.group(1)
    return "d", text


def assemble(asm, op, args):
    if op in PLAIN and not args:
        return [PLAIN[op]]
    if op in BRANCHES and len(args) == 1:
        return [BRANCHES[op], asm.relative(args[0], 2)]
    if op == "dbnz" and len(args) == 2:
        if args[0].lower() == "y":
            return [0xFE, asm.relative(args[1], 2)]
        return [0x6E, asm.byte(args[0]), asm.relative(args[1], 3)]
    if op == "cbne" and len(args) == 2:
        shape, value = operand(args[0])
        return [0xDE if shape == "d+x" else 0x2E, asm.byte(value), asm.relative(args[1], 3)]
    operands = [operand(text) for text in args]
    code = TABLE.get((op, *(shape for shape, _ in operands)))
    if code is None:
        return None
    out = []
    for shape, value in reversed(operands):  # the source comes first
        if value is None:
            continue
        if "w" in shape:
            word = asm.word(value)
            out += [word & 0xFF, word >> 8]
        else:
            out.append(asm.byte(value))
    return [code, *out]
