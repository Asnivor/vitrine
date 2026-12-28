# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""Fujitsu's MB8841, for asm.py. The mnemonics are the maker's, in small letters. `jmp` stays in its page of 64 bytes;
`jpl` and `call` reach everything. All three are taken only while the status is on. `jpa` has the page's address."""

PLAIN = {name: code for code, name in enumerate(
    "nop outo outp outr tay tath tatl tas icy icm stic x rol l adc and daa das ink inr tya ttha ttla tsa dcy dcm stdc xx "
    "ror st sbc or setr setc rstr rstc tstr tsti tstv tsts tstc tstz sts ls rts neg c eor".split())}
PLAIN["rti"] = 0x3C
WITH_BIT = {"sbit": 0x30, "rbit": 0x34, "tbit": 0x38, "setd": 0x40, "rstd": 0x44, "tstd": 0x48, "tba": 0x4C, "xd": 0x50}
WITH_DIGIT = {"ai": 0x70, "lyi": 0x80, "li": 0x90, "cyi": 0xA0, "ci": 0xB0}


def assemble(asm, op, args):
    if op in PLAIN and not args:
        return [PLAIN[op]]
    if len(args) != 1:
        return None
    value = asm.value(args[0])
    if op in WITH_BIT:
        return [WITH_BIT[op] | value & 3]
    if op in WITH_DIGIT:
        return [WITH_DIGIT[op] | value & 15]
    if op == "xyd":
        return [0x54 | value & 3]
    if op == "lxi":
        return [0x58 | value & 7]
    if op in ("en", "dis"):
        return [0x3E if op == "en" else 0x3F, value & 255]
    if op == "jpa":
        return [0x3D, value >> 6 & 31]
    if op in ("call", "jpl"):
        return [(0x60 if op == "call" else 0x68) | value >> 8 & 7, value & 255]
    if op == "jmp":
        if asm.passno == 2 and value >> 6 != asm.pc + 1 >> 6:
            raise ValueError(f"{args[0]} is in another page")
        return [0xC0 | value & 63]
    return None
