# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""The eZ80's instructions that our test ROMs use, for asm.py: the Z80's (cpu_z80.py) and some of the new ones.
`adl 1` makes the addresses and the words that follow 24 bits wide, `adl 0` 16 again; a suffix (.sis .lis .sil .lil) says
it for one instruction. dw is always 16 bits, dl 24."""
import re

import cpu_z80
from cpu_z80 import R8, RP

SUFFIX = {"sis": 0x40, "lis": 0x49, "sil": 0x52, "lil": 0x5B}
PLAIN = {"stmix": 0x7D, "rsmix": 0x7E, "slp": 0x76}
MARK = 1 << 40  # on a word of 24 bits, so that its upper part is known from a byte


class State:
    adl = False


def three(v):
    return [v & 0xFF, v >> 8 & 0xFF, v >> 16 & 0xFF]


def assemble(asm, op, args):
    if asm.pc == 0:
        State.adl = False
    if op == "adl" and len(args) == 1:
        State.adl = asm.value(args[0]) != 0
        return []
    if op == "dl":
        return [b for a in args for b in three(asm.value(a))]
    op, _, suffix = op.partition(".")
    if suffix and suffix not in SUFFIX:
        return None
    wide = suffix.endswith("il") if suffix else State.adl
    prefix = [SUFFIX[suffix]] if suffix else []
    asm.pc += len(prefix)
    try:
        body = new(asm, op, args)
        if body is None:
            body = as_z80(asm, op, args, wide)
    finally:
        asm.pc -= len(prefix)
    return None if body is None else prefix + body


def as_z80(asm, op, args, wide):
    if not wide:
        return cpu_z80.assemble(asm, op, args)
    asm.word = lambda text: asm.value(text) & 0xFFFFFF | MARK
    try:
        body = cpu_z80.assemble(asm, op, args)
    finally:
        del asm.word
    if body is None:
        return None
    return [b for part in body for b in ([part & 0xFF, part >> 8 & 0xFF] if part >= MARK >> 8 else [part])]


def new(asm, op, args):
    a = [re.sub(r"\s+", "", x.lower()) for x in args]
    if op in PLAIN and not a:
        return [0xED, PLAIN[op]]
    if op == "in0" and len(a) == 2 and a[0] in R8 and a[0] != "(hl)":
        return [0xED, R8[a[0]] << 3, asm.byte(args[1].strip()[1:-1])]
    if op == "out0" and len(a) == 2 and a[1] in R8 and a[1] != "(hl)":
        return [0xED, 0x01 | R8[a[1]] << 3, asm.byte(args[0].strip()[1:-1])]
    if op == "mlt" and len(a) == 1 and a[0] in RP:
        return [0xED, 0x4C | RP[a[0]] << 4]
    if op == "tst" and len(a) == 2 and a[0] == "a":
        return [0xED, 0x04 | R8[a[1]] << 3] if a[1] in R8 else [0xED, 0x64, asm.byte(args[1])]
    if op == "ld" and len(a) == 2:
        if a[1] == "(hl)" and a[0] in ("bc", "de", "hl"):
            return [0xED, 0x07 | RP[a[0]] << 4]
        if a[0] == "(hl)" and a[1] in ("bc", "de", "hl"):
            return [0xED, 0x0F | RP[a[1]] << 4]
        if a == ["mb", "a"]:
            return [0xED, 0x6D]
        if a == ["a", "mb"]:
            return [0xED, 0x6E]
        if a == ["i", "hl"]:
            return [0xED, 0xC7]
    return None
