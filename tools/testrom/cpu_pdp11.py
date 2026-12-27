# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""The PDP-11's instructions, as its Soviet microprocessors have them (1801VM1, 1801VM2, 581), for asm.py, with DEC's names
and order (the source first). Operands: `r0`, `(r0)`, `(r0)+`, `@(r0)+`, `-(r0)`, `@-(r0)`, `n(r0)`, `@n(r0)`, `#n`, `@#n`, and an
address alone, or with @ before it, by its distance. A number is one of asm.py's ($1F). Words are low byte first: `dw`."""
import re

BOTH = {"mov": 1, "cmp": 2, "bit": 3, "bic": 4, "bis": 5}  # these have a byte form too
ONE = {"clr": 0o050, "com": 0o051, "inc": 0o052, "dec": 0o053, "neg": 0o054, "adc": 0o055, "sbc": 0o056, "tst": 0o057,
       "ror": 0o060, "rol": 0o061, "asr": 0o062, "asl": 0o063}
WORDS = {"jmp": 0o0001, "swab": 0o0003, "sxt": 0o0067, "mtps": 0o1064, "mfps": 0o1067}
BRANCH = {"br": 0x01, "bne": 0x02, "beq": 0x03, "bge": 0x04, "blt": 0x05, "bgt": 0x06, "ble": 0x07, "bpl": 0x80,
          "bmi": 0x81, "bhi": 0x82, "blos": 0x83, "bvc": 0x84, "bvs": 0x85, "bcc": 0x86, "bhis": 0x86, "bcs": 0x87,
          "blo": 0x87, "emt": 0x88, "trap": 0x89}
EXTENDED = {"mul": 0o070, "div": 0o071, "ash": 0o072, "ashc": 0o073}  # not on the 1801VM1
PLAIN = {"halt": 0, "wait": 1, "rti": 2, "bpt": 3, "iot": 4, "reset": 5, "rtt": 6, "nop": 0o240, "clc": 0o241,
         "clv": 0o242, "clz": 0o244, "cln": 0o250, "ccc": 0o257, "sec": 0o261, "sev": 0o262, "sez": 0o264, "sen": 0o270,
         "scc": 0o277}
REGISTER = {**{f"r{n}": n for n in range(8)}, "sp": 6, "pc": 7}
NAME = r"(r[0-7]|sp|pc)"


def operand(asm, text, before):
    """An operand's six bits, and the word behind the instruction if it has one. `before`: the bytes up to that word."""
    text = text.strip()
    low = text.lower()
    if low in REGISTER:
        return REGISTER[low], []
    deferred = low.startswith("@")
    rest = text[1:].strip() if deferred else text
    if rest.lower() in REGISTER:
        return 0o10 | REGISTER[rest.lower()], []
    if rest.startswith("#"):
        return (0o37 if deferred else 0o27), [asm.word(rest[1:])]
    if m := re.fullmatch(rf"\({NAME}\)(\+?)", rest, re.I):
        number = REGISTER[m.group(1).lower()]
        if m.group(2):
            return (0o30 if deferred else 0o20) | number, []
        return (0o70 | number, [0]) if deferred else (0o10 | number, [])
    if m := re.fullmatch(rf"-\({NAME}\)", rest, re.I):
        return (0o50 if deferred else 0o40) | REGISTER[m.group(1).lower()], []
    if m := re.fullmatch(rf"(.+)\({NAME}\)", rest, re.I):
        return (0o70 if deferred else 0o60) | REGISTER[m.group(2).lower()], [asm.word(m.group(1))]
    away = asm.value(rest) - (asm.pc + before + 2)
    return (0o77 if deferred else 0o67), [away & 0xFFFF]


def words(*values):
    return [part for value in values for part in (value & 0xFF, value >> 8)]


def needed(text):
    if text.strip().lower() not in REGISTER:
        raise ValueError(f"{text!r} isn't a register")
    return REGISTER[text.strip().lower()]


def with_one(asm, code, text):
    bits, behind = operand(asm, text, 2)
    return words(code | bits, *behind)


def with_two(asm, code, args):
    source, first = operand(asm, args[0], 2)
    target, second = operand(asm, args[1], 2 + 2 * len(first))
    return words(code | source << 6 | target, *first, *second)


def assemble(asm, op, args):
    if asm.pc & 1:
        raise ValueError("an instruction at an odd address")
    count = len(args)
    if op in PLAIN and not count:
        return words(PLAIN[op])
    if op in BOTH and count == 2:
        return with_two(asm, BOTH[op] << 12, args)
    if op[:-1] in BOTH and op[-1] == "b" and count == 2:
        return with_two(asm, 0x8000 | BOTH[op[:-1]] << 12, args)
    if op in ("add", "sub") and count == 2:
        return with_two(asm, 0o160000 if op == "sub" else 0o060000, args)
    if op in ONE and count == 1:
        return with_one(asm, ONE[op] << 6, args[0])
    if op[:-1] in ONE and op[-1] == "b" and count == 1:
        return with_one(asm, 0x8000 | ONE[op[:-1]] << 6, args[0])
    if op in WORDS and count == 1:
        return with_one(asm, WORDS[op] << 6, args[0])
    if op in ("emt", "trap") and count <= 1:
        return [asm.byte(args[0]) if count else 0, BRANCH[op]]
    if op in BRANCH and count == 1:
        away = asm.value(args[0]) - (asm.pc + 2)
        if asm.passno == 2 and (away & 1 or not -256 <= away <= 254):
            raise ValueError(f"{args[0]} is {away} bytes away")
        return [away >> 1 & 0xFF, BRANCH[op]]
    if op == "sob" and count == 2:
        back = asm.pc + 2 - asm.value(args[1])
        if asm.passno == 2 and (back & 1 or not 0 <= back <= 126):
            raise ValueError(f"{args[1]} is {back} bytes back")
        return words(0o077000 | needed(args[0]) << 6 | back >> 1 & 63)
    if op in ("jsr", "xor") and count == 2:
        return with_one(asm, (0o004000 if op == "jsr" else 0o074000) | needed(args[0]) << 6, args[1])
    if op in EXTENDED and count == 2:  # the register last
        return with_one(asm, EXTENDED[op] << 9 | needed(args[1]) << 6, args[0])
    if op == "rts" and count == 1:
        return words(0o000200 | needed(args[0]))
    if op == "mark" and count == 1:
        return words(0o006400 | asm.value(args[0]) & 63)
    return None
