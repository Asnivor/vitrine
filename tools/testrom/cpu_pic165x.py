# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""General Instrument's PIC1650 and PIC1655, for asm.py; use --scattered, --size $200 and --fill 0. Words of twelve bits:
addresses count words, and the file has their low byte first. The mnemonics are those that Microchip kept, with `w` or
`f` after a register for where the result goes. The chip starts at $1FF."""
ADDRESSES_WORDS = True

PLAIN = {"nop": 0x000, "clrw": 0x040}
TO_FILE = {"movwf": 0x020, "clrf": 0x060}
ON_BYTE = {"subwf": 0x080, "decf": 0x0C0, "iorwf": 0x100, "andwf": 0x140, "xorwf": 0x180, "addwf": 0x1C0, "movf": 0x200,
           "comf": 0x240, "incf": 0x280, "decfsz": 0x2C0, "rrf": 0x300, "rlf": 0x340, "swapf": 0x380, "incfsz": 0x3C0}
ON_BIT = {"bcf": 0x400, "bsf": 0x500, "btfsc": 0x600, "btfss": 0x700}
LITERAL = {"retlw": 0x800, "movlw": 0xC00, "iorlw": 0xD00, "andlw": 0xE00, "xorlw": 0xF00}


def assemble(asm, op, args):
    if op in PLAIN and not args:
        return [PLAIN[op]]
    if op in TO_FILE:
        return [TO_FILE[op] | asm.value(args[0]) & 0x1F]
    if op in ON_BYTE:
        return [ON_BYTE[op] | {"w": 0, "f": 0x20}[args[1].strip().lower()] | asm.value(args[0]) & 0x1F]
    if op in ON_BIT:
        return [ON_BIT[op] | (asm.value(args[1]) & 7) << 5 | asm.value(args[0]) & 0x1F]
    if op in LITERAL:
        return [LITERAL[op] | asm.value(args[0]) & 0xFF]
    if op == "goto":
        return [0xA00 | asm.value(args[0]) & 0x1FF]
    if op == "call":
        to = asm.value(args[0])
        if to > 0xFF and asm.passno == 2:
            raise ValueError(f"a call can't reach {args[0]}")
        return [0x900 | to & 0xFF]
    return None


def scatter(rom):
    """Nothing moves, but each word's low byte comes first."""
    return b"".join(rom[at + 1:at + 2] + rom[at:at + 1] for at in range(0, len(rom), 2))
