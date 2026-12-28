# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""National's COP420 and COP421, for asm.py. RAM is written row,digit. `jp` is the one-byte jump inside a page of 64
bytes (or anywhere in pages 2 and 3), `jsrp` the one-byte call of page 2 from outside those two."""
PLAIN = {
    "clra": [0x00], "nop": [0x44], "ret": [0x48], "retsk": [0x49], "rc": [0x32], "sc": [0x22], "xas": [0x4F],
    "ske": [0x21], "skc": [0x20], "add": [0x31], "comp": [0x40], "camq": [0x33, 0x3C], "inl": [0x33, 0x2E],
    "obd": [0x33, 0x3E], "cqma": [0x33, 0x2C], "inin": [0x33, 0x28], "ing": [0x33, 0x2A], "skgz": [0x33, 0x21],
    "omg": [0x33, 0x3A], "cab": [0x50],
}
SKIP_G = [0x01, 0x11, 0x03, 0x13]
SKIP_M = [0x01, 0x11, 0x03, 0x13]
SET_M = [0x4D, 0x47, 0x46, 0x4B]


def ram(asm, args):
    return (asm.value(args[0]) & 3) << 4 | asm.value(args[1]) & 15


def assemble(asm, op, args):
    if op in PLAIN and not args:
        return PLAIN[op]
    if op in ("jmp", "jsr"):
        v = asm.value(args[0])
        return [(0x60 if op == "jmp" else 0x68) | v >> 8 & 3, v & 0xFF]
    if op in ("jp", "jsrp"):
        return near(asm, op, args[0])
    if op == "lbi":
        at = ram(asm, args)
        digit = at & 15
        return [at & 0x30 | digit - 1 & 15] if digit == 0 or digit > 8 else [0x33, 0x80 | at]
    if op == "ldd":
        return [0x23, ram(asm, args)]
    if op in ("ld", "x"):
        return [(0x05 if op == "ld" else 0x06) | (asm.value(args[0]) & 3) << 4]
    if op in ("stii", "aisc"):
        return [(0x70 if op == "stii" else 0x50) | asm.value(args[0]) & 15]
    if op in ("ogi", "lei"):
        return [0x33, (0x50 if op == "ogi" else 0x60) | asm.value(args[0]) & 15]
    if op == "skgbz":
        return [0x33, SKIP_G[asm.value(args[0])]]
    if op in ("skmbz", "smb"):
        return [(SKIP_M if op == "skmbz" else SET_M)[asm.value(args[0])]]
    return None


def near(asm, op, text):
    v = asm.value(text)
    after = asm.pc + 1
    middle = after >> 6 in (2, 3)  # the pages that a program calls, where the jump reaches both
    if op == "jsrp":
        good, code = not middle and v >> 6 == 2, 0x80 | v & 0x3F
    elif middle:
        good, code = v >> 6 in (2, 3), 0x80 | v & 0x7F
    else:
        good, code = v >> 6 == after >> 6, 0xC0 | v & 0x3F
    if asm.passno == 2 and (not good or code == 0xFF):
        raise ValueError(f"{op} can't reach {text}")
    return [code]
