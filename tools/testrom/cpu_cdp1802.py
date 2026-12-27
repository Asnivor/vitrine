# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""The RCA CDP1802's instructions for asm.py, with RCA's names. A register is `r0` to `r15` (or `ra` to `rf`), a port 1 to 7.
A short branch has to stay on the page of its second byte. One name more, `ldw r,n`, loads a register with a word by way
of D, in six bytes. Words are high byte first: `dwbe` for data."""
import re

PLAIN = {"idl": 0x00, "irx": 0x60, "ret": 0x70, "dis": 0x71, "ldxa": 0x72, "stxd": 0x73, "adc": 0x74, "sdb": 0x75,
         "shrc": 0x76, "smb": 0x77, "sav": 0x78, "mark": 0x79, "req": 0x7A, "seq": 0x7B, "shlc": 0x7E, "nop": 0xC4,
         "lsnq": 0xC5, "lsnz": 0xC6, "lsnf": 0xC7, "lskp": 0xC8, "lsie": 0xCC, "lsq": 0xCD, "lsz": 0xCE, "lsdf": 0xCF,
         "skp": 0x38, "ldx": 0xF0, "or": 0xF1, "and": 0xF2, "xor": 0xF3, "add": 0xF4, "sd": 0xF5, "shr": 0xF6, "sm": 0xF7,
         "shl": 0xFE}
WITH_REGISTER = {"ldn": 0x00, "inc": 0x10, "dec": 0x20, "lda": 0x40, "str": 0x50, "glo": 0x80, "ghi": 0x90, "plo": 0xA0,
                 "phi": 0xB0, "sep": 0xD0, "sex": 0xE0}
IMMEDIATE = {"adci": 0x7C, "sdbi": 0x7D, "smbi": 0x7F, "ldi": 0xF8, "ori": 0xF9, "ani": 0xFA, "xri": 0xFB, "adi": 0xFC,
             "sdi": 0xFD, "smi": 0xFF}
SHORT = {"br": 0x30, "bq": 0x31, "bz": 0x32, "bdf": 0x33, "b1": 0x34, "b2": 0x35, "b3": 0x36, "b4": 0x37, "bnq": 0x39,
         "bnz": 0x3A, "bnf": 0x3B, "bn1": 0x3C, "bn2": 0x3D, "bn3": 0x3E, "bn4": 0x3F}
LONG = {"lbr": 0xC0, "lbq": 0xC1, "lbz": 0xC2, "lbdf": 0xC3, "lbnq": 0xC9, "lbnz": 0xCA, "lbnf": 0xCB}


def register(text):
    m = re.fullmatch(r"r(\d+|[a-f])", text.strip(), re.I)
    number = (int(m.group(1)) if m.group(1).isdigit() else int(m.group(1), 16)) if m else 16
    if number > 15:
        raise ValueError(f"{text!r} isn't a register")
    return number


def assemble(asm, op, args):
    count = len(args)
    if op in PLAIN and not count:
        return [PLAIN[op]]
    if op in WITH_REGISTER and count == 1:
        r = register(args[0])
        if op == "ldn" and not r:
            raise ValueError("ldn r0 is idl")
        return [WITH_REGISTER[op] | r]
    if op in IMMEDIATE and count == 1:
        return [IMMEDIATE[op], asm.byte(args[0])]
    if op in SHORT and count == 1:
        target = asm.word(args[0])
        if asm.passno == 2 and target >> 8 != (asm.pc + 1) >> 8:
            raise ValueError(f"{args[0]} is on another page")
        return [SHORT[op], target & 0xFF]
    if op in LONG and count == 1:
        target = asm.word(args[0])
        return [LONG[op], target >> 8, target & 0xFF]
    if op in ("out", "inp") and count == 1:
        port = asm.value(args[0])
        if not 1 <= port <= 7:
            raise ValueError("a port is 1 to 7")
        return [(0x60 if op == "out" else 0x68) | port]
    if op == "ldw" and count == 2:
        r, value = register(args[0]), asm.word(args[1])
        return [0xF8, value >> 8, 0xB0 | r, 0xF8, value & 0xFF, 0xA0 | r]
    return None
