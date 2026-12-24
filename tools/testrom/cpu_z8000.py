# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""The Z8001's instructions in segmented mode, for asm.py, from the tables of Zilog's Z8000 CPU Reference Manual.

Operands: r0, rh0, rl0, rr0, rq0; #value; @rr2; seg:offset and seg:offset(r1) (always the long form of an address);
rr2(#offset); rr2(r1). Left out: the block instructions but ldi, ldir, cpir and their like, and the special ports.
Data is big-endian: use dwbe.
"""
import re

CC = {"f": 0, "lt": 1, "le": 2, "ule": 3, "ov": 4, "pe": 4, "mi": 5, "z": 6, "eq": 6, "c": 7, "ult": 7, "ge": 9,
      "gt": 10, "ugt": 11, "nov": 12, "po": 12, "pl": 13, "nz": 14, "ne": 14, "nc": 15, "uge": 15}
ALU = {"add": 0x00, "sub": 0x02, "or": 0x04, "and": 0x06, "xor": 0x08, "cp": 0x0A}
LONG = {"cpl": 0x10, "subl": 0x12, "ldl": 0x14, "addl": 0x16, "multl": 0x18, "mult": 0x19, "divl": 0x1A, "div": 0x1B}
SINGLE = {"com": 0, "neg": 2, "test": 4, "tset": 6, "clr": 8}
BIT = {"res": 0x22, "set": 0x24, "bit": 0x26}
SHIFT = {"sll": (1, 1), "srl": (1, -1), "sla": (9, 1), "sra": (9, -1)}
ROTATE = {"rl": 0, "rr": 4, "rlc": 8, "rrc": 12}
CONTROL = {"fcw": 2, "refresh": 3, "psapseg": 4, "psapoff": 5, "nspseg": 6, "nspoff": 7}
PLAIN = {"nop": 0x8D07, "halt": 0x7A00, "iret": 0x7B00, "mset": 0x7B08, "mres": 0x7B09, "mbit": 0x7B0A}
LOAD_KIND = {"b": 0, "": 1, "l": 5}


def register(text):
    """(size, number): b, w, l or q."""
    m = re.fullmatch(r"(rh|rl|rr|rq|r)(\d+)", text.strip().lower())
    if not m:
        return None
    kind, n = m.group(1), int(m.group(2))
    if kind in ("rh", "rl"):
        return ("b", n + (8 if kind == "rl" else 0)) if n < 8 else None
    size = {"r": ("w", 1), "rr": ("l", 2), "rq": ("q", 4)}[kind]
    return (size[0], n) if n < 16 and n % size[1] == 0 else None


def of_size(text, size):
    r = register(text)
    return r[1] if r and r[0] == size else None


def words(*values):
    return [b for v in values for b in (v >> 8 & 0xFF, v & 0xFF)]


def number(asm, text, size):
    if size == "b":
        return [asm.byte(text) * 0x101]
    if size == "w":
        return [asm.word(text)]
    v = asm.value(text) & 0xFFFFFFFF
    return [v >> 16, v & 0xFFFF]


def memory(asm, text):
    """(mode, field, words) of @rr or an address; None for anything else."""
    text = text.strip()
    if text.startswith("@"):
        n = of_size(text[1:], "l")
        return None if not n else (0, n, [])
    m = re.fullmatch(r"([^:'\"]+):(.+?)(?:\((r\d+)\))?", text, re.I)
    if not m:
        return None
    index = 0
    if m.group(3):
        index = of_size(m.group(3), "w")
        if not index:
            return None
    return 1, index, [0x8000 | (asm.value(m.group(1)) & 0x7F) << 8, asm.word(m.group(2))]


def operand(asm, text, size):
    """The same with registers and numbers."""
    if text.strip().startswith("#"):
        return 0, 0, number(asm, text.strip()[1:], size)
    n = of_size(text, size)
    return (2, n, []) if n is not None else memory(asm, text)


def form(op, where, low):
    mode, field, more = where
    return words(mode << 14 | op << 8 | field << 4 | low, *more)


def split_size(op, names):
    """add -> (add, w); addb -> (add, b)"""
    if op in names:
        return op, "w"
    return (op[:-1], "b") if op.endswith("b") and op[:-1] in names else (None, None)


def away(asm, text, length, unit, low, high):
    v = asm.value(text) - (asm.pc + length)
    if asm.passno == 1:
        return 0
    if v % unit or not low <= v <= high:
        raise ValueError(f"{text} is {v} bytes away")
    return v


def assemble(asm, op, args):
    n = len(args)
    a = [x.strip() for x in args]
    if n == 0 and op in PLAIN:
        return words(PLAIN[op])

    name, size = split_size(op, ALU)
    if name and n == 2:
        wide = size == "w"
        d = of_size(a[0], size)
        if d is not None:
            s = operand(asm, a[1], size)
            return None if s is None else form(ALU[name] + wide, s, d)
        if name == "cp" and a[1].startswith("#"):
            m = memory(asm, a[0])
            return None if m is None else form(0x0C + wide, m, 1) + words(*number(asm, a[1][1:], size))
        return None
    if op in LONG and n == 2:
        to, source = {"multl": ("q", "l"), "divl": ("q", "l"), "mult": ("l", "w"), "div": ("l", "w")}.get(op, ("l", "l"))
        d = of_size(a[0], to)
        if d is not None:
            s = operand(asm, a[1], source)
            if s is not None:
                return form(LONG[op], s, d)
    if op in ("ld", "ldb", "ldl") and n == 2:
        return load(asm, op, a)
    if op == "ldk" and n == 2:
        d, v = of_size(a[0], "w"), asm.value(a[1].lstrip("#"))
        return None if d is None or not 0 <= v < 16 else words(0xBD00 | d << 4 | v)
    if op == "lda" and n == 2:
        d, m = of_size(a[0], "l"), memory(asm, a[1])
        return None if d is None or m is None or m[0] != 1 else form(0x36, m, d)
    if op == "ldar" and n == 2:
        d = of_size(a[0], "l")
        return None if d is None else words(0x3400 | d, away(asm, a[1], 4, 1, -32768, 32767) & 0xFFFF)
    if op == "ldm" and n == 3:
        count = asm.value(a[2].lstrip("#")) - 1
        for low, r, m in ((1, a[0], a[1]), (9, a[1], a[0])):
            r = of_size(r, "w")
            if r is not None:
                m = memory(asm, m)
                return None if m is None else words(m[0] << 14 | 0x1C00 | m[1] << 4 | low, r << 8 | count, *m[2])
        return None
    name, size = split_size(op, SINGLE)
    if op == "testl" and n == 1:
        s = operand(asm, a[0], "l")
        return None if s is None else form(0x1C, s, 0 if s[0] == 2 else 8)
    if name and n == 1:
        s = operand(asm, a[0], size)
        return None if s is None or a[0].startswith("#") else form(0x0C + (size == "w"), s, SINGLE[name])
    name, size = split_size(op, ("inc", "dec"))
    if name and n in (1, 2):
        s = operand(asm, a[0], size)
        by = asm.value(a[1].lstrip("#")) if n == 2 else 1
        if s is None or not 1 <= by <= 16:
            return None
        return form((0x28 if name == "inc" else 0x2A) + (size == "w"), s, by - 1)
    name, size = split_size(op, ("ex",))
    if name and n == 2:
        d, s = of_size(a[0], size), operand(asm, a[1], size)
        return None if d is None or s is None else form(0x2C + (size == "w"), s, d)
    name, size = split_size(op, BIT)
    if name and n == 2:
        s = operand(asm, a[0], size)
        return None if s is None else form(BIT[name] + (size == "w"), s, asm.value(a[1].lstrip("#")) & 15)
    if op in ("push", "pushl", "pop", "popl") and n == 2:
        size = "l" if op.endswith("l") else "w"
        stack, other = (a[0], a[1]) if op.startswith("push") else (a[1], a[0])
        stack = of_size(stack[1:], "l") if stack.startswith("@") else None
        if not stack:
            return None
        if other.startswith("#"):
            return words(0x0D09 | stack << 4, asm.word(other[1:])) if op == "push" else None
        s = operand(asm, other, size)
        code = {"pushl": 0x11, "push": 0x13, "popl": 0x15, "pop": 0x17}[op]
        return None if s is None else words(s[0] << 14 | code << 8 | stack << 4 | s[1], *s[2])
    return jumps(asm, op, a) or others(asm, op, a)


def load(asm, op, a):
    size = {"ld": "w", "ldb": "b", "ldl": "l"}[op]
    suffix = op[2:]
    kind = LOAD_KIND[suffix]
    for store, r, m in ((False, a[0], a[1]), (True, a[1], a[0])):
        r = of_size(r, size)
        if r is None:
            continue
        if not store and op == "ldb" and m.startswith("#"):
            return words(0xC000 | r << 8 | asm.byte(m[1:]))
        based = re.fullmatch(r"(rr\d+)\((.+)\)", m, re.I)
        if based:
            base = of_size(based.group(1), "l")
            code = kind + (2 if store else 0)
            index = of_size(based.group(2), "w")
            if index:
                return words(0x7000 | code << 8 | base << 4 | r, index << 8)
            return words(0x3000 | code << 8 | base << 4 | r, asm.word(based.group(2).lstrip("#"))) if base else None
        if store:
            m = memory(asm, m)
            code = 0x1D if op == "ldl" else 0x2E + (size == "w")
        else:
            m = operand(asm, m, size)
            code = 0x14 if op == "ldl" else 0x20 + (size == "w")
        return None if m is None else form(code, m, r)
    if a[1].startswith("#") and op != "ldl":
        m = memory(asm, a[0])
        return None if m is None else form(0x0C + (size == "w"), m, 5) + words(*number(asm, a[1][1:], size))
    return None


def jumps(asm, op, a):
    n = len(a)
    if op in ("jr", "jp") and n in (1, 2):
        cc = 8 if n == 1 else CC.get(a[0].lower())
        if cc is None:
            return None
        if op == "jr":
            return words(0xE000 | cc << 8 | (away(asm, a[-1], 2, 2, -256, 254) >> 1 & 0xFF))
        m = memory(asm, a[-1])
        return None if m is None else form(0x1E, m, cc)
    if op == "ret" and n < 2:
        cc = CC.get(a[0].lower()) if n else 8
        return None if cc is None else words(0x9E00 | cc)
    if op == "call" and n == 1:
        m = memory(asm, a[0])
        return None if m is None else form(0x1F, m, 0)
    if op == "calr" and n == 1:
        return words(0xD000 | (-away(asm, a[0], 2, 2, -4094, 4096) >> 1 & 0xFFF))
    if op in ("djnz", "dbjnz") and n == 2:
        r = of_size(a[0], "w" if op == "djnz" else "b")
        back = -away(asm, a[1], 2, 2, -254, 0) >> 1
        return None if r is None else words(0xF000 | r << 8 | (0x80 if op == "djnz" else 0) | back)
    return None


def others(asm, op, a):
    n = len(a)
    if op == "sc" and n == 1:
        return words(0x7F00 | asm.byte(a[0].lstrip("#")))
    if op in ("ei", "di"):
        which = {x.lower() for x in a}
        if not which or which - {"vi", "nvi"}:
            return None
        return words(0x7C00 | (4 if op == "ei" else 0) | ("vi" not in which) << 1 | ("nvi" not in which))
    if op == "ldctl" and n == 2:
        for low, r, c in ((0, a[0], a[1]), (8, a[1], a[0])):
            if c.lower() in CONTROL and of_size(r, "w") is not None:
                return words(0x7D00 | of_size(r, "w") << 4 | low | CONTROL[c.lower()])
    name, size = split_size(op, ("in", "out"))
    if name and n == 2:
        r, port = (a[0], a[1]) if name == "in" else (a[1], a[0])
        r = of_size(r, size)
        if r is None:
            return None
        wide = size == "w"
        if port.startswith("@"):
            p = of_size(port[1:], "w")
            return None if not p else words((0x3C if name == "in" else 0x3E) + wide << 8 | p << 4 | r)
        return words(0x3A00 | wide << 8 | r << 4 | (4 if name == "in" else 6), asm.word(port))
    base = op[:-1] if op[-1:] in "bl" and op[:-1] in SHIFT else op
    if base in SHIFT and n == 2 and op != "sl":
        size = {"b": "b", "l": "l"}.get(op[len(base):], "w")
        r, by = of_size(a[0], size), asm.value(a[1].lstrip("#"))
        if r is None:
            return None
        kind, sign = SHIFT[base]
        return words(0xB200 | (size != "b") << 8 | r << 4 | kind | (4 if size == "l" else 0), sign * by & 0xFFFF)
    name, size = split_size(op, ROTATE)
    if name and n in (1, 2):
        r, by = of_size(a[0], size), asm.value(a[1].lstrip("#")) if n == 2 else 1
        return None if r is None or by not in (1, 2) else words(
            0xB200 | (size == "w") << 8 | r << 4 | ROTATE[name] | (by - 1) << 1)
    name, size = split_size(op, ("adc", "sbc"))
    if name and n == 2:
        d, s = of_size(a[0], size), of_size(a[1], size)
        return None if d is None or s is None else words((0xB4 if name == "adc" else 0xB6) + (size == "w") << 8 | s << 4 | d)
    if op in ("extsb", "exts", "extsl") and n == 1:
        size, low = {"extsb": ("w", 0), "exts": ("l", 10), "extsl": ("q", 7)}[op]
        r = of_size(a[0], size)
        return None if r is None else words(0xB100 | r << 4 | low)
    m = re.fullmatch(r"ld([id])(r?)(b?)", op)
    if m and n == 3:
        d, s, count = of_size(a[0][1:], "l"), of_size(a[1][1:], "l"), of_size(a[2], "w")
        if not d or not s or count is None:
            return None
        return words(0xBA01 | (not m.group(3)) << 8 | s << 4 | (8 if m.group(1) == "d" else 0),
                     count << 8 | d << 4 | (0 if m.group(2) else 8))
    return None
