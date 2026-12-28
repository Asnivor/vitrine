# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""Sharp's SM8500 series and the SM8521, for asm.py. The target comes first, as Sharp writes it.

`r0` to `r7` and `rr0` to `rr14` are registers; a plain expression is a place in the register file, and so are r8 to r15.
Memory by a byte is `@r1`, `(r1)+`, `-(r1)` or `$20(r1)`; by a word `@rr2`, `(rr2)+`, `-(rr2)` or `$1234(rr2)`, and without
a register `@$1234`. r0 and rr0 are no index. Bits are `#n` after the place, and `bf` is the bit flag.
"""
import re

SUMS = ["cmp", "add", "sub", "adc", "sbc", "and", "or", "xor", "mov"]
WIDE = [name + "w" for name in SUMS[:8]]
UNARY = ["clr", "neg", "com", "rr", "rl", "rrc", "rlc", "srl", "inc", "dec", "sra", "sll", "da", "swap", "push", "pop"]
CONDITIONS = ["f", "lt", "le", "ule", "ov", "mi", "z", "c", "t", "ge", "gt", "ugt", "nov", "pl", "nz", "nc"]
BIT_SUMS = ["bcmp", "band", "bor", "bxor"]
PAIR_UNARY = {"incw": 0x18, "decw": 0x19, "pushw": 0x1E, "popw": 0x1F, "exts": 0x2C}
PLAIN = {"stop": 0xF0, "halt": 0xF1, "ret": 0xF8, "iret": 0xF9, "clrc": 0xFA, "comc": 0xFB, "setc": 0xFC, "ei": 0xFD,
         "di": 0xFE, "nop": 0xFF}
PAIRS = [0, 8, 2, 10, 4, 12, 6, 14]


class Operand:
    """`kind` is r, rr, file, near (memory by a byte), far (by a word) or # (a constant)."""

    def __init__(self, asm, text):
        self.kind, self.code, self.tail, self.text = "file", 0, [], text
        if text.startswith("#"):
            self.kind, self.text = "#", text[1:]
        elif m := re.match(r"r(\d+)$", text, re.I):
            self.code = int(m[1])
            self.kind = "r" if self.code < 8 else "file"
        elif m := re.match(r"rr(\d+)$", text, re.I):
            self.kind, self.code = "rr", PAIRS.index(int(m[1]))
        elif m := re.match(r"(?:@(rr?\d+)|\((rr?\d+)\)\+|-\((rr?\d+)\))$", text, re.I):
            self.by_register(m[m.lastindex], {1: 0x00, 2: 0x40, 3: 0xC0}[m.lastindex])
        elif text.startswith("@"):
            self.kind, self.code, self.tail = "far", 0x80, wide_bytes(asm, text[1:])
        elif m := re.match(r"(.+)\((rr?\d+)\)$", text, re.I):
            self.by_register(m[2], 0x80)
            if self.code & 7 == 0:
                raise ValueError("register 0 is no index")
            self.tail = wide_bytes(asm, m[1]) if self.kind == "far" else [asm.byte(m[1])]
        else:
            self.code = asm.byte(text)

    def by_register(self, name, mode):
        number = int(name.lstrip("rR"))
        if name.lower().startswith("rr"):
            self.kind, self.code = "far", mode | PAIRS.index(number)
        else:
            self.kind, self.code = "near", mode | number

    @property
    def place(self):
        """Its number in the file."""
        return PAIRS[self.code] if self.kind == "rr" else self.code


def wide_bytes(asm, text):
    value = asm.word(text)
    return [value >> 8, value & 0xFF]


def bit(asm, text):
    return asm.byte(text.lstrip("#")) & 7


def sums(asm, op, left, right):
    kind = SUMS.index(op)
    move = op == "mov"
    if right.kind == "#":
        value = asm.byte(right.text)
        if left.kind == "near" and op in ("cmp", "mov"):
            return [0x5B if move else 0x5A, left.code, *left.tail, value]
        if move and left.kind == "r":
            return [0xC0 | left.code, value]
        if move and left.kind == "file" and 0x10 <= left.code <= 0x17:
            return [0xC8 | left.code & 7, value]
        if move and left.kind == "file" and left.code == 0x1E:
            return [0x2E, value]
        return [0x50 | kind, value, left.code] if left.kind in ("r", "file") else None
    if left.kind == "r" and right.kind in ("near", "far"):
        return [(0x20 if right.kind == "near" else 0x30) | kind, right.code | left.code << 3, *right.tail]
    if move and right.kind == "r" and left.kind in ("near", "far"):
        return [0x29 if left.kind == "near" else 0x39, left.code | right.code << 3, *left.tail]
    if left.kind not in ("r", "file") or right.kind not in ("r", "file"):
        return None
    if not move and left.kind == right.kind == "r":
        return [0x10 | kind, left.code << 3 | right.code]
    if move and left.kind == "r":
        return [0xB0 | left.code, right.code]
    if move and right.kind == "r":
        return [0xB8 | right.code, left.code]
    return [0x40 | kind, right.code, left.code]


def wide(asm, op, left, right):
    if op != "movw":
        kind = WIDE.index(op)
        if right.kind == "#":
            return [0x68 | kind, left.place, *wide_bytes(asm, right.text)]
        return [0x60 | kind, right.place, left.place]
    if right.kind == "#":
        return [0x78 | left.code if left.kind == "rr" else 0x4B] + ([] if left.kind == "rr" else [left.code]) + \
            wide_bytes(asm, right.text)
    if left.kind == right.kind == "rr":
        return [0x3C, left.code << 3 | right.code]
    if left.kind == "rr" and right.kind == "far":
        return [0x3A, right.code | left.code << 3, *right.tail]
    if left.kind == "far" and right.kind == "rr":
        return [0x3B, left.code | right.code << 3, *left.tail]
    if "near" in (left.kind, right.kind) or "far" in (left.kind, right.kind):
        return None
    return [0x4A, right.place, left.place]


def one_bit(asm, op, args):
    """A bit of the file, of a byte by a register, or of the last page."""
    where, number = Operand(asm, args[0]), bit(asm, args[1])
    upper = op in ("bbs", "bset")
    branch, count = op in ("bbc", "bbs"), 3
    if where.kind in ("r", "rr", "file"):
        code = [(0x80 if branch else 0xA0) | upper << 3 | number, where.place]
    else:
        if where.kind == "near" and where.code >> 6 == 2:
            where_bits, offset = (where.code & 7) << 3, where.tail[0]
        elif where.kind == "far" and where.tail and where.code == 0x80 and where.tail[0] == 0xFF:
            where_bits, offset = 0, where.tail[1]
        else:
            return None
        code, count = [(0x2A if branch else 0x1C) | upper, where_bits | number, offset], 4
    return code + [asm.relative(args[2], count)] if branch else code


def jump(asm, op, args):
    code = 8
    if len(args) == 2:
        code, args = CONDITIONS.index(args[0].lower()), args[1:]
    if op == "br":
        return [0xD0 | code, asm.relative(args[0], 2)]
    if m := re.match(r"rr(\d+)$", args[0], re.I):
        return [0x3E if op == "jmp" else 0x3F, PAIRS.index(int(m[1]))]
    if m := re.match(r"@(.+?)(?:\(r(\d)\))?$", args[0], re.I):
        return [0x3E if op == "jmp" else 0x3F, 0x40 | int(m[2] or 0) << 3, *wide_bytes(asm, m[1])]
    return [0x90 | code if op == "jmp" else 0x49, *wide_bytes(asm, args[0])]


def assemble(asm, op, args):
    count = len(args)
    if op in PLAIN and count == 0:
        return [PLAIN[op]]
    if op in ("br", "jmp", "call") and count in (1, 2):
        return jump(asm, op, args)
    if op == "cals" and count == 1:
        target = asm.word(args[0])
        return [0xE0 | target >> 8 & 15, target & 0xFF]
    if op == "dbnz" and count == 2:
        return [0x70 | Operand(asm, args[0]).code & 7, asm.relative(args[1], 2)]
    if op in ("bbc", "bbs") and count == 3 or op in ("bclr", "bset") and count == 2:
        return one_bit(asm, op, args)
    if op == "bmov" and count == 3 and args[2].lower() == "bf":
        return [0x4E, 0x40 | bit(asm, args[1]), Operand(asm, args[0]).place]
    if op in ("bmov", *BIT_SUMS) and count == 3 and args[0].lower() == "bf":
        kind = 0 if op == "bmov" else BIT_SUMS.index(op) << 6
        return [0x4E if op == "bmov" else 0x4F, kind | bit(asm, args[2]), Operand(asm, args[1]).place]
    operands = [Operand(asm, text) for text in args]
    if op in UNARY and count == 1:
        kind = UNARY.index(op)
        if operands[0].kind == "near":
            return [0x1A | kind >> 3, (operands[0].code & 7) << 3 | kind & 7]
        return [kind, operands[0].place]
    if op in PAIR_UNARY and count == 1:
        return [PAIR_UNARY[op], operands[0].place]
    if op in SUMS and count == 2:
        return sums(asm, op, *operands)
    if op in ("movw", *WIDE) and count == 2:
        return wide(asm, op, *operands)
    if op == "btst" and count == 2:
        return [0x2F, operands[0].place, asm.byte(operands[1].text)]
    if op in ("mult", "div") and count == 2:
        code = 0x4C if op == "mult" else 0x5C
        if operands[1].kind == "#":
            return [code + 1, asm.byte(operands[1].text), operands[0].place]
        return [code, operands[1].place, operands[0].place]
    if op == "movm" and count == 3:
        last = operands[2]
        return [0x5F if last.kind == "#" else 0x5E, operands[0].place, asm.byte(operands[1].text),
                asm.byte(last.text) if last.kind == "#" else last.place]
    return None
