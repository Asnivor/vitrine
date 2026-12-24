# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""The 68000 instructions that Vitrine's test ROMs use, for asm.py. Branches always have a word's displacement and
absolute addresses are always long, so that no size depends on a label. Register lists are only for the stack:
`movem.l d0-d3/a0,-(sp)` and back."""
import re

SIZES = {"b": 0, "w": 1, "l": 2}
MOVE_SIZES = {"b": 1, "w": 3, "l": 2}
CONDITIONS = ["t", "f", "hi", "ls", "cc", "cs", "ne", "eq", "vc", "vs", "pl", "mi", "ge", "lt", "gt", "le"]
PLAIN = {"nop": 0x4E71, "rts": 0x4E75, "rte": 0x4E73, "reset": 0x4E70, "illegal": 0x4AFC}
ONE = {"clr": 0x4200, "tst": 0x4A00, "not": 0x4600, "neg": 0x4400}
TWO = {"add": 0xD000, "sub": 0x9000, "and": 0xC000, "or": 0x8000, "cmp": 0xB000, "eor": 0xB000}
IMMEDIATE = {"or": 0x0000, "and": 0x0200, "sub": 0x0400, "add": 0x0600, "eor": 0x0A00, "cmp": 0x0C00}
BITS = {"btst": 0, "bchg": 1, "bclr": 2, "bset": 3}
SHIFTS = {"as": 0, "ls": 1, "rox": 2, "ro": 3}
LONG_BY_WORD = {"mulu": 0xC0C0, "muls": 0xC1C0, "divu": 0x80C0, "divs": 0x81C0}


def register(text, kind):
    text = text.lower()
    if kind == "a" and text == "sp":
        return 7
    m = re.fullmatch(kind + "([0-7])", text)
    return int(m.group(1)) if m else None


def words(*values):
    return [b for v in values for b in ((v >> 8) & 0xFF, v & 0xFF)]


def long(asm, text):
    v = asm.value(text)
    return words(v >> 16, v)


def immediate(asm, text, size):
    if size == "l":
        return long(asm, text)
    return [0, asm.byte(text)] if size == "b" else words(asm.word(text))


def place(asm, text, size):
    """An operand's six bits of mode and register, and the words after the instruction."""
    if (r := register(text, "d")) is not None:
        return r, []
    if (r := register(text, "a")) is not None:
        return 0x08 | r, []
    if text.startswith("#"):
        return 0x3C, immediate(asm, text[1:], size)
    m = re.fullmatch(r"(.*)\((a[0-7]|sp)\)(\+?)", text, re.I)
    if m:
        r = register(m.group(2), "a")
        before = m.group(1).strip()
        if m.group(3):
            return 0x18 | r, []
        if before in ("", "-"):
            return (0x20 if before else 0x10) | r, []
        return 0x28 | r, words(asm.word(before))
    return 0x39, long(asm, text)


def register_list(text):
    """Bit 0 is D0, bit 15 is A7."""
    mask = 0
    for part in text.lower().split("/"):
        ends = [("da".index(p[0])) * 8 + int(p[1]) for p in part.split("-")]
        for r in range(ends[0], ends[-1] + 1):
            mask |= 1 << r
    return mask


def assemble(asm, op, args):
    if op in PLAIN and not args:
        return words(PLAIN[op])
    name, _, size = op.partition(".")
    size = size or "w"
    if size not in SIZES:
        return None
    bits = SIZES[size] << 6
    if name in ("bra", "bsr") or (name[0] == "b" and name[1:] in CONDITIONS[2:]):
        code = {"bra": 0, "bsr": 1}.get(name) if name in ("bra", "bsr") else CONDITIONS.index(name[1:])
        return words(0x6000 | code << 8, distance(asm, args[0]))
    if name == "dbra" or (name[:2] == "db" and name[2:] in CONDITIONS):
        code = 1 if name == "dbra" else CONDITIONS.index(name[2:])
        return words(0x50C8 | code << 8 | register(args[0], "d"), distance(asm, args[1]))
    if name == "stop":
        return words(0x4E72, asm.word(args[0][1:]))
    if name == "trap":
        return words(0x4E40 | asm.value(args[0][1:]))
    if name in ("jmp", "jsr"):
        ea, more = place(asm, args[0], "l")
        return words((0x4EC0 if name == "jmp" else 0x4E80) | ea) + more
    if name in ONE:
        ea, more = place(asm, args[0], size)
        return words(ONE[name] | bits | ea) + more
    if name == "swap":
        return words(0x4840 | register(args[0], "d"))
    if name == "ext":
        return words((0x4880 if size == "w" else 0x48C0) | register(args[0], "d"))
    if len(args) != 2:
        return None
    source, target = args
    if name == "movem":
        if target.lower() == "-(sp)":
            mask = register_list(source)
            return words(0x48A7 | (size == "l") << 6, int(f"{mask:016b}"[::-1], 2))
        return words(0x4C9F | (size == "l") << 6, register_list(target))
    if name in ("move", "movea"):
        return move(asm, source, target, size)
    if name == "moveq":
        return [0x70 | register(target, "d") << 1, asm.byte(source[1:])]
    if name == "lea":
        ea, more = place(asm, source, "l")
        return words(0x41C0 | register(target, "a") << 9 | ea) + more
    if name in ("addq", "subq"):
        ea, more = place(asm, target, size)
        return words((0x5000 if name == "addq" else 0x5100) | (asm.value(source[1:]) & 7) << 9 | bits | ea) + more
    if name in BITS:
        ea, more = place(asm, target, "b")
        if source.startswith("#"):
            return words(0x0800 | BITS[name] << 6 | ea, asm.value(source[1:])) + more
        return words(0x0100 | register(source, "d") << 9 | BITS[name] << 6 | ea) + more
    if name[:-1] in SHIFTS and name[-1] in "lr":
        by_register = not source.startswith("#")
        count = register(source, "d") if by_register else asm.value(source[1:]) & 7
        return words(0xE000 | count << 9 | (name[-1] == "l") << 8 | bits | by_register << 5 | SHIFTS[name[:-1]] << 3 |
                     register(target, "d"))
    if name in LONG_BY_WORD:
        ea, more = place(asm, source, "w")
        return words(LONG_BY_WORD[name] | register(target, "d") << 9 | ea) + more
    return arithmetic(asm, name.removesuffix("a") if name != "a" else name, source, target, size)


def distance(asm, text):
    v = asm.value(text) - (asm.pc + 2)
    return v & 0xFFFF


def move(asm, source, target, size):
    if target.lower() == "sr":
        ea, more = place(asm, source, "w")
        return words(0x46C0 | ea) + more
    if source.lower() == "sr":
        ea, more = place(asm, target, "w")
        return words(0x40C0 | ea) + more
    if target.lower() == "usp":
        return words(0x4E60 | register(source, "a"))
    ea, more = place(asm, source, size)
    to, after = place(asm, target, size)
    return words(MOVE_SIZES[size] << 12 | (to & 7) << 9 | (to >> 3) << 6 | ea) + more + after


def arithmetic(asm, name, source, target, size):
    if name not in TWO:
        return None
    address = register(target, "a")
    if address is not None and name in ("add", "sub", "cmp"):
        ea, more = place(asm, source, size)
        return words(TWO[name] | address << 9 | (0x1C0 if size == "l" else 0x0C0) | ea) + more
    bits = SIZES[size] << 6
    if source.startswith("#"):
        ea, more = place(asm, target, size)
        return words(IMMEDIATE[name] | bits | ea) + immediate(asm, source[1:], size) + more
    to = register(target, "d")
    if to is not None and name != "eor":
        ea, more = place(asm, source, size)
        return words(TWO[name] | to << 9 | bits | ea) + more
    if name == "cmp":
        return None
    ea, more = place(asm, target, size)
    return words(TWO[name] | register(source, "d") << 9 | 0x100 | bits | ea) + more
