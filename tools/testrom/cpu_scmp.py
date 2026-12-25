# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""National's SC/MP, for asm.py. Memory is written `ld 5(p2)`, `ld @-1(p2)` (the pointer is moved) or, relative to the
program counter, `ld label`; `e(p2)` takes the displacement from the extension register. Jumps take a label, or
`0(p1)`. `lo` and `hi` of a label give what XPAL and XPAH need; a jump through a pointer goes to the byte after it, so
load a pointer with the address less one."""
import re

MEMORY = {"ld": 0xC0, "st": 0xC8, "and": 0xD0, "or": 0xD8, "xor": 0xE0, "dad": 0xE8, "add": 0xF0, "cad": 0xF8}
IMMEDIATE = {"ldi": 0xC4, "ani": 0xD4, "ori": 0xDC, "xri": 0xE4, "dai": 0xEC, "adi": 0xF4, "cai": 0xFC, "dly": 0x8F}
JUMPS = {"jmp": 0x90, "jp": 0x94, "jz": 0x98, "jnz": 0x9C}
COUNTS = {"ild": 0xA8, "dld": 0xB8}
POINTERS = {"xpal": 0x30, "xpah": 0x34, "xppc": 0x3C}
PLAIN = {
    "halt": 0x00, "xae": 0x01, "ccl": 0x02, "scl": 0x03, "dint": 0x04, "ien": 0x05, "csa": 0x06, "cas": 0x07, "nop": 0x08,
    "sio": 0x19, "sr": 0x1C, "srl": 0x1D, "rr": 0x1E, "rrl": 0x1F,
    "lde": 0x40, "ane": 0x50, "ore": 0x58, "xre": 0x60, "dae": 0x68, "ade": 0x70, "cae": 0x78,
}


def assemble(asm, op, args):
    if op in PLAIN and not args:
        return [PLAIN[op]]
    if len(args) != 1:
        return None
    text = args[0]
    if op in POINTERS:
        m = re.fullmatch(r"p([0-3])", text, re.I)
        return [POINTERS[op] | int(m.group(1))] if m else None
    if op in IMMEDIATE:
        return [IMMEDIATE[op], asm.byte(text)]
    if op not in MEMORY and op not in JUMPS and op not in COUNTS:
        return None
    code = MEMORY.get(op, JUMPS.get(op, COUNTS.get(op)))
    m = re.fullmatch(r"(@?)(.*)\(p([1-3])\)", text, re.I)
    if not m:
        # The program counter is on the last byte read: a jump is counted from the next instruction, as the pointer
        # is stepped once more before the fetch, and data from the displacement's own address.
        return [code, asm.relative(text, 2 if op in JUMPS else 1)]
    if m.group(1):
        if op not in MEMORY:
            return None
        code |= 4
    if m.group(2).strip().lower() == "e":
        return [code | int(m.group(3)), 0x80]
    return [code | int(m.group(3)), asm.byte(m.group(2), signed=True)]
