# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""The 65816's instructions, for asm.py: the 65C02's (cpu_65c02.py), and its own. `rep` and `sep` also tell the assembler how
wide A, X and Y are from there on, in the order of the source: 8 bits until the first. `long:` before an address
gives the form with a bank, `[p]` and `[p], y` go by a long pointer, and `n, s` and `(n, s), y` by the stack."""
import re

import cpu_65c02
from cpu_6502 import GROUP1

PLAIN = {
    "phb": 0x8B, "phd": 0x0B, "phk": 0x4B, "plb": 0xAB, "pld": 0x2B, "rtl": 0x6B, "tcd": 0x5B, "tcs": 0x1B, "tdc": 0x7B,
    "tsc": 0x3B, "txy": 0x9B, "tyx": 0xBB, "xba": 0xEB, "xce": 0xFB,
}
INDEXED = ("ldx", "ldy", "cpx", "cpy")
WIDE = {"pass": 0, "a": False, "x": False}


def three(value):
    return [value & 0xFF, value >> 8 & 0xFF, value >> 16 & 0xFF]


def assemble(asm, op, args):
    if WIDE["pass"] != asm.passno:
        WIDE.update({"pass": asm.passno, "a": False, "x": False})
    if op in PLAIN and not args:
        return [PLAIN[op]]
    text = args[0] if args else ""
    index = args[1].lower() if len(args) == 2 else ""
    if op in ("rep", "sep"):
        bits = asm.byte(text[1:])
        for flag, name in ((0x20, "a"), (0x10, "x")):
            if bits & flag:
                WIDE[name] = op == "rep"
        return [0xC2 if op == "rep" else 0xE2, bits]
    if op == "cop":
        return [0x02, asm.byte(text.lstrip("#"))]
    if op in ("mvn", "mvp"):  # the source's bank, and then where to
        return [0x54 if op == "mvn" else 0x44, asm.byte(args[1]), asm.byte(args[0])]
    if op == "pea":
        word = asm.word(text)
        return [0xF4, word & 0xFF, word >> 8]
    if op == "pei":
        return [0xD4, asm.byte(text[1:-1])]
    if op in ("brl", "per"):
        offset = asm.value(text) - (asm.pc + 3)
        return [0x82 if op == "brl" else 0x62, offset & 0xFF, offset >> 8 & 0xFF]
    if op in ("jml", "jsl"):
        if text.startswith("["):
            word = asm.word(text[1:-1])
            return [0xDC, word & 0xFF, word >> 8]
        return [0x5C if op == "jml" else 0x22] + three(asm.value(text))
    if op == "jsr" and re.match(r"\(.*,\s*x\s*\)$", text, re.I):
        word = asm.word(re.match(r"\((.*),", text).group(1))
        return [0xFC, word & 0xFF, word >> 8]
    if text.startswith("#") and not index and (op in GROUP1 or op == "bit" or op in INDEXED):
        code = cpu_65c02.assemble(asm, op, ["#0"])
        if code and WIDE["x" if op in INDEXED else "a"]:
            word = asm.word(text[1:])
            return [code[0], word & 0xFF, word >> 8]
    if op in GROUP1 and args:
        base = GROUP1[op]
        if text.lower().startswith("long:") and index in ("", "x"):
            return [base | (0x1F if index else 0x0F)] + three(asm.value(text[5:]))
        if text.startswith("[") and index in ("", "y"):
            return [base | (0x17 if index else 0x07), asm.byte(text[1:-1])]
        if index == "s":
            return [base | 0x03, asm.byte(text)]
        m = re.match(r"\((.*),\s*s\s*\)$", text, re.I)
        if m and index == "y":
            return [base | 0x13, asm.byte(m.group(1))]
    return cpu_65c02.assemble(asm, op, args)
