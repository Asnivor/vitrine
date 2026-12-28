# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""The two RISC processors in the Atari Jaguar: Tom's GPU and Jerry's DSP, in the syntax of Atari's manual.

A jump's condition comes first, if there is one: `jr ne,.loop`, `jump (r0)`. The instruction after a jump is still done.
"""
import re

BOTH = {"add": 0, "addc": 1, "sub": 4, "subc": 5, "and": 9, "or": 10, "xor": 11, "mult": 16, "imult": 17, "imultn": 18,
        "imacn": 20, "div": 21, "sh": 23, "sha": 26, "ror": 28, "cmp": 30, "move": 34, "moveta": 36, "movefa": 37,
        "mmult": 54, "mtoi": 55, "normi": 56}
TARGET = {"neg": 8, "not": 12, "resmac": 19, "abs": 22, "sat8": 32, "sat16": 33, "sat16s": 33, "sat32s": 42,
          "mirror": 48, "sat24": 62, "pack": 63}
QUICK = {"addq": 2, "addqt": 3, "subq": 6, "subqt": 7, "shrq": 25, "sharq": 27, "rorq": 29, "subqmod": 32,
         "addqmod": 63}
BIT = {"btst": 13, "bset": 14, "bclr": 15, "moveq": 35}
LOADS = {"loadb": 39, "loadw": 40, "load": 41, "loadp": 42}
STORES = {"storeb": 45, "storew": 46, "store": 47, "storep": 48}
CONDITIONS = {"": 0, "ne": 1, "eq": 2, "cc": 4, "hi": 5, "cs": 8, "pl": 20, "mi": 24}


def bad(asm, why):
    return type("AsmError", (ValueError,), {})(why)


def register(asm, text):
    m = re.fullmatch(r"r(\d+)", text.strip().lower())
    if not m or int(m.group(1)) > 31:
        raise bad(asm, f"{text} isn't a register")
    return int(m.group(1))


def number(asm, text, low, high):
    if not text.startswith("#"):
        raise bad(asm, f"{text} has no #")
    value = asm.value(text[1:])
    if asm.passno == 2 and not low <= value <= high:
        raise bad(asm, f"{text} = {value} isn't between {low} and {high}")
    return value


def memory(asm, text, plain, indexed, by_register):
    """An address in brackets: the instruction's code and its five bits."""
    m = re.fullmatch(r"\(\s*(r\d+)\s*(?:\+\s*(.+?)\s*)?\)", text.strip(), re.I)
    if not m:
        raise bad(asm, f"{text} isn't an address")
    base = register(asm, m.group(1))
    if m.group(2) is None:
        return plain, base
    if base not in (14, 15) or indexed is None:
        raise bad(asm, f"{text}: only r14 and r15 take an index, and only for long words")
    if re.fullmatch(r"r\d+", m.group(2), re.I):
        return by_register + base - 14, register(asm, m.group(2))
    return indexed + base - 14, number(asm, "#" + m.group(2), 1, 32) & 31


def one(asm, op, args):
    if op == "nop":
        return 57, 0, 0
    if op == "move" and args[0].lower() == "pc":
        return 51, 0, register(asm, args[1])
    if op in BOTH:
        return BOTH[op], register(asm, args[0]), register(asm, args[1])
    if op in TARGET:
        return TARGET[op], 0, register(asm, args[0])
    if op == "unpack":
        return 63, 1, register(asm, args[0])
    if op in QUICK:
        return QUICK[op], number(asm, args[0], 1, 32) & 31, register(asm, args[1])
    if op == "shlq":
        return 24, 32 - number(asm, args[0], 1, 32) & 31, register(asm, args[1])
    if op in BIT:
        return BIT[op], number(asm, args[0], 0, 31) & 31, register(asm, args[1])
    if op == "cmpq":
        return 31, number(asm, args[0], -16, 15) & 31, register(asm, args[1])
    if op in LOADS:
        code, source = memory(asm, args[0], LOADS[op], 43 if op == "load" else None, 58)
        return code, source, register(asm, args[1])
    if op in STORES:
        code, source = memory(asm, args[1], STORES[op], 49 if op == "store" else None, 60)
        return code, source, register(asm, args[0])
    if op in ("jr", "jump"):
        condition = args[0].lower() if len(args) > 1 else ""
        if condition not in CONDITIONS:
            raise bad(asm, f"{args[0]} isn't a condition")
        if op == "jump":
            return 52, register(asm, args[-1].strip("() ")), CONDITIONS[condition]
        away = (asm.value(args[-1]) - asm.pc - 2) // 2
        if asm.passno == 2 and not -16 <= away <= 15:
            raise bad(asm, f"{args[-1]} is {away} words away")
        return 53, away & 31, CONDITIONS[condition]
    return None


def assemble(asm, op, args):
    if op == "long":
        words = [part for a in args for part in (asm.value(a) >> 16 & 0xFFFF, asm.value(a) & 0xFFFF)]
    elif op == "movei":  # the lower half comes first
        value = number(asm, args[0], -0x80000000, 0xFFFFFFFF)
        words = [38 << 10 | register(asm, args[1]), value & 0xFFFF, value >> 16 & 0xFFFF]
    else:
        code = one(asm, op, args)
        if code is None:
            return None
        words = [code[0] << 10 | code[1] << 5 | code[2]]
    return [byte for word in words for byte in (word >> 8, word & 0xFF)]
