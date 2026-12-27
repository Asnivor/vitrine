# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""The nameless processor of the 15IE-00-013 terminal, for asm.py. Its instructions have no names that anyone knows of, so
these are ours. A register is `r0` to `r15`, of the bank in use; the accumulator goes without saying.
  ldi r,n  lda r  sta r  ldn n  add r  and r  xor r       jmp address  jmpr r
  rol  ror  inc  dec  not  clr                            in port  out port  bank n
  dsz r   counts down, and skips the next instruction if the register was 0
  ske r   skips if they are equal
  ifn c   the next instruction only if the condition is false: c is a flag's number, or `minus`, `carry`
  if c    the next instruction only if it is true
  set n   res n   a flag, or `carry` (res alone)"""
import re

WITH_REGISTER = {"add": 0x00, "dsz": 0x40, "jmpr": 0x70, "and": 0x90, "xor": 0xA0, "ske": 0xB0, "lda": 0xD0, "sta": 0xE0}
PLAIN = {"rol": 0x33, "ror": 0x35, "inc": 0x51, "dec": 0x5B, "not": 0x5D, "clr": 0x5F}
CONDITIONS = {"minus": 5, "carry": 6}


def register(text):
    m = re.fullmatch(r"r(\d+)", text.strip(), re.I)
    if not m or int(m.group(1)) > 15:
        raise ValueError(f"{text!r} isn't a register")
    return int(m.group(1))


def condition(asm, text):
    text = text.strip().lower()
    return CONDITIONS[text] if text in CONDITIONS else asm.value(text) & 7


def assemble(asm, op, args):
    count = len(args)
    if op in PLAIN and not count:
        return [PLAIN[op]]
    if op in WITH_REGISTER and count == 1:
        return [WITH_REGISTER[op] | register(args[0])]
    if op == "ldi" and count == 2:
        return [0x20 | register(args[0]), asm.byte(args[1])]
    if op == "ldn" and count == 1:
        return [0x30, asm.byte(args[0])]
    if op == "jmp" and count == 1:  # to the byte after the one that it names
        before = asm.value(args[0]) - 1 & 0xFFF
        return [0x10 | before >> 8, before & 0xFF]
    if op in ("in", "out") and count == 1:
        return [(0x60 if op == "in" else 0xF0) | asm.value(args[0]) & 15]
    if op == "bank" and count == 1:
        return [0xFF if asm.value(args[0]) == 0 else 0xFE]
    if op in ("if", "ifn") and count == 1:  # it skips when the condition is the other way
        return [(0x80 if op == "if" else 0x88) | condition(asm, args[0])]
    if op in ("set", "res") and count == 1:
        number = 5 if args[0].strip().lower() == "carry" else asm.value(args[0]) & 7
        return [(0xC8 if op == "set" else 0xC0) | number]
    return None
