# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""Matsushita's MN1400, for asm.py. The mnemonics are the maker's, in small letters; the branches are written by what
they test: `bz`, `bnz`, `bc`, `bnc`, `bp`, `bnp` and `bs0`, `bn0`, `bs1`, `bn1`. A branch stays in its page of 256
bytes, `jmp` and `cal` reach everything."""

PLAIN = {name: code for code, name in enumerate(
    "nop tax tya tay and or xor a cpl c st stic stdc l lic ldc ote otmd otd cco ina inb rco sco tacl tacu tcal tcau "
    "dc ec sl ret".split())}
PLAIN.update({"rc": 0x28, "rp": 0x29, "sc": 0x2A, "sp": 0x2B, "icy": 0x2C, "dcy": 0x2D, "icm": 0x2E, "dcm": 0x2F})
WITH_DIGIT = {"li": 0x50, "ly": 0x60, "andi": 0x70, "ai": 0x80, "ci": 0x90, "cy": 0xA0, "sm": 0xB0, "rm": 0xC0, "tb": 0xD0,
              "otie": 0xF0}
BRANCH = {"bn0": 0x3A, "bs0": 0x3B, "bn1": 0x3C, "bs1": 0x3D, "bnz": 0xE2, "bz": 0xE3, "bnc": 0xE4, "bc": 0xE5, "bnp": 0xE8,
          "bp": 0xE9}


def assemble(asm, op, args):
    if op in PLAIN and not args:
        return [PLAIN[op]]
    if op in ("ld", "std"):
        return [(0x20 if op == "ld" else 0x24) | asm.value(args[0]) & 3]
    if op == "lx":
        return [0x30 | asm.value(args[0]) & 7]
    if op in WITH_DIGIT:
        return [WITH_DIGIT[op] | asm.value(args[0]) & 15]
    if op in ("jmp", "cal"):
        to = asm.value(args[0])
        return [(0x40 if op == "jmp" else 0x48) | to >> 8 & 7, to & 255]
    if op in BRANCH:
        to = asm.value(args[0])
        if asm.passno == 2 and to >> 8 != asm.pc >> 8:
            raise ValueError(f"{args[0]} is in another page")
        return [BRANCH[op], to & 255]
    return None
