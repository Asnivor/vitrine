# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""cpu_arm.py's instructions and what architecture 4T added to them: ldrh, strh, ldrsb and ldrsh with [rn], [rn,#n],
[rn,#n]! and [rn],#n; umull, umlal, smull and smlal; bx; and ldi with a condition.
`cpu thumb` goes on in Thumb code."""
import re

import cpu_arm
from cpu_arm import CONDITIONS, bad, number, register

HALF = {"ldrh": (1, 0xB0), "strh": (0, 0xB0), "ldrsb": (1, 0xD0), "ldrsh": (1, 0xF0)}
LONG = {"umull": 0, "umlal": 1, "smull": 2, "smlal": 3}


def half(asm, op, condition, args):
    load, kind = HALF[op]
    text = args[1].strip()
    after = len(args) > 2
    m = re.match(r"\[([^,\]]+)(?:,([^\]]+))?\](!?)$", text)
    if not m:
        raise bad(asm, text)
    offset = number(asm, args[2] if after else m.group(2)) if after or m.group(2) else 0
    if abs(offset) > 255:
        raise bad(asm, f"{offset} is too far")
    code = condition << 28 | 1 << 22 | kind | (1 << 20 if load else 0) | register(asm, m.group(1)) << 16
    code |= register(asm, args[0]) << 12 | (0 if after else 1 << 24) | (1 << 21 if m.group(3) else 0)
    return code | (1 << 23 if offset >= 0 else 0) | (abs(offset) & 0xF0) << 4 | abs(offset) & 15


def assemble(asm, op, args):
    code = None
    if op.startswith("bx") and op[2:] in CONDITIONS:
        code = CONDITIONS[op[2:]] << 28 | 0x012FFF10 | register(asm, args[0])
    for name in LONG:
        if op.startswith(name) and op[len(name):] in CONDITIONS:
            low, high, rm, rs = (register(asm, a) for a in args)
            code = CONDITIONS[op[len(name):]] << 28 | 0x00800090 | LONG[name] << 21 | high << 16 | low << 12 | rs << 8 | rm
    if op.startswith("ldi") and op[3:] in CONDITIONS and op != "ldi":
        words = cpu_arm.assemble(asm, "ldi", args)
        return [b & 0x0F | CONDITIONS[op[3:]] << 4 if at % 4 == 3 else b for at, b in enumerate(words)]
    if op in HALF:
        code = half(asm, op, 14, args)
    if code is None:
        return cpu_arm.assemble(asm, op, args)
    if asm.pc % 4:
        raise bad(asm, "not at a word")
    return [code >> place & 0xFF for place in (0, 8, 16, 24)]
