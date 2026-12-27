# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""Texas Instruments' TMS7000 family, for asm.py: the source first and then the destination, as TI writes them.

  a, b, r12, p4       the accumulators, a register of the file and a port; r(NAME) and p(NAME) take an expression
  %5                  a value;  @label  memory;  @label(b)  the same plus B;  *r5  where the register pair r4, r5 points
  movd %label,r5      a word into r4 (high) and r5 (low)
  btjo %1,r3,label    a jump if any of the bits is one, btjz if any is zero; djnz r3,label; btjop, btjzp for a port
"""
import re

TWO = {"mov": 2, "and": 3, "or": 4, "xor": 5, "btjo": 6, "btjz": 7, "add": 8, "adc": 9, "sub": 10, "sbb": 11, "mpy": 12,
       "cmp": 13, "dac": 14, "dsb": 15}
FORMS = {"ba": 0x60, "ra": 0x10, "rb": 0x30, "rr": 0x40, "%a": 0x20, "%b": 0x50, "%r": 0x70}
PORTS = {"movp": 2, "andp": 3, "orp": 4, "xorp": 5, "btjop": 6, "btjzp": 7}
ONE = {"dec": 2, "inc": 3, "inv": 4, "clr": 5, "xchb": 6, "swap": 7, "push": 8, "pop": 9, "djnz": 10, "decd": 11,
       "rr": 12, "rrc": 13, "rl": 14, "rlc": 15}
LONG = {"lda": 0x8A, "sta": 0x8B, "br": 0x8C, "cmpa": 0x8D, "call": 0x8E}
JUMPS = {"jmp": 0xE0, "jn": 0xE1, "jeq": 0xE2, "jz": 0xE2, "jhs": 0xE3, "jc": 0xE3, "jp": 0xE4, "jpz": 0xE5, "jne": 0xE6,
         "jnz": 0xE6, "jl": 0xE7, "jnc": 0xE7}
PLAIN = {"nop": 0x00, "idle": 0x01, "eint": 0x05, "dint": 0x06, "setc": 0x07, "stsp": 0x09, "rets": 0x0A, "reti": 0x0B,
         "ldsp": 0x0D, "tsta": 0xB0, "clrc": 0xB0, "tstb": 0xC1}


def operand(asm, text):
    """Its kind (a, b, r, p or %) and its byte, if it has one."""
    low = text.lower()
    if low in ("a", "b"):
        return low, []
    if text.startswith("%"):
        return "%", [asm.byte(text[1:])]
    m = re.fullmatch(r"([rp])(\d+|\(.+\))", text, re.I)
    if not m:
        raise ValueError(f"{text} is no operand")
    return m.group(1).lower(), [asm.byte(m.group(2))]


def assemble(asm, op, args):
    count = len(args)
    if op in PLAIN and not args:
        return [PLAIN[op]]
    if op in JUMPS and count == 1:
        return [JUMPS[op], asm.relative(args[0], 2)]
    if op == "trap" and count == 1:
        return [0xFF - asm.byte(args[0])]
    if op in ("push", "pop") and args[0].lower() == "st":
        return [0x0E if op == "push" else 0x08]
    if op in LONG and count == 1:
        m = re.fullmatch(r"\*r(\d+|\(.+\))", args[0], re.I)
        if m:
            return [LONG[op] + 0x10, asm.byte(m.group(1))]
        m = re.fullmatch(r"@(.*?)(\(b\))?", args[0], re.I)
        if not m:
            return None
        w = asm.word(m.group(1))
        return [LONG[op] + (0x20 if m.group(2) else 0), w >> 8, w & 0xFF]
    if op == "movd" and count == 2:
        to = operand(asm, args[1])[1]
        m = re.fullmatch(r"%(.*?)(\(b\))?", args[0], re.I)
        if not m:
            return [0x98, *operand(asm, args[0])[1], *to]
        w = asm.word(m.group(1))
        return [0xA8 if m.group(2) else 0x88, w >> 8, w & 0xFF, *to]
    if op in ONE and count == (2 if op == "djnz" else 1):
        kind, data = operand(asm, args[0])
        code = [{"a": 0xB0, "b": 0xC0, "r": 0xD0}[kind] | ONE[op], *data]
        return code + [asm.relative(args[1], len(code) + 1)] if op == "djnz" else code
    jump = op.startswith("btj")
    if (op not in TWO and op not in PORTS) or count != (3 if jump else 2):
        return None
    (source, first), (to, second) = operand(asm, args[0]), operand(asm, args[1])
    if op == "movp" and source == "p":
        code = [0x80 if to == "a" else 0x91, *first]
    elif op in PORTS:
        code = [{"a": 0x80, "b": 0x90, "%": 0xA0}[source] | PORTS[op], *first, *second]
    elif op == "mov" and source + to in ("ab", "ar", "br"):
        code = [{"ab": 0xC0, "ar": 0xD0, "br": 0xD1}[source + to], *second]
    elif source + to in FORMS:
        code = [FORMS[source + to] | TWO[op], *first, *second]
    else:
        return None
    return code + [asm.relative(args[2], len(code) + 1)] if jump else code
