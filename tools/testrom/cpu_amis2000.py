# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""AMI's S2000 family, for asm.py; use --size $800 and --scattered, which leaves out the addresses $400 to $5FF that the
S2150 doesn't have. The mnemonics are AMI's. `pp` and the file of `xci` and the others are written as what the chip makes of
them. `jmp` stays in its page of 64 bytes and `jms` calls the page 15 of its 1 KB; `ljmp` and `ljms` go anywhere, with two PP."""

PLAIN = {name: code for code, name in enumerate(
    "nop halt rt rts psh psl and sos sbe szc stc rsc lae xae inp eur cma xabu lab xab adcs xor add sam disb mvs out disn"
    .split())}
PLAIN.update({"ldf": 0x28, "szi": 0x29, "rf1": 0x2A, "sf1": 0x2B, "rf2": 0x2C, "sf2": 0x2D, "tf1": 0x2E, "tf2": 0x2F})
WITH_BIT = {"szm": 0x1C, "stm": 0x20, "rsm": 0x24, "lbz": 0x40, "lbf": 0x44, "lbe": 0x48, "lbep": 0x4C}
WITH_FILE = {"xci": 0x30, "xcd": 0x34, "xc": 0x38, "lam": 0x3C}
JUMPS = {"jms": 0x80, "ljms": 0x80, "jmp": 0xC0, "ljmp": 0xC0}


def assemble(asm, op, args):
    if op in PLAIN and not args:
        return [PLAIN[op]]
    if len(args) != 1:
        return None
    value = asm.value(args[0])
    if op in WITH_BIT:
        return [WITH_BIT[op] | value & 3]
    if op in WITH_FILE:
        return [WITH_FILE[op] | ~value & 3]
    if op in ("adis", "lai"):
        return [(0x50 if op == "adis" else 0x70) | value & 15]
    if op == "pp":
        return [0x60 | ~value & 15]
    if op in JUMPS:
        jump = [JUMPS[op] | value & 63]
        if op.startswith("l"):
            return [0x60 | ~(value >> 6) & 15, 0x60 | ~(value >> 10) & 7] + jump
        if asm.passno == 2 and value >> 6 != (asm.pc >> 6 | 15 if op == "jms" else asm.pc >> 6):
            raise ValueError(f"{op} can't reach {args[0]}")
        return jump
    return None


def scatter(rom):
    return rom[:0x400] + rom[0x600:0x800]
