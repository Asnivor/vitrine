# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""HP's Capricorn (the Series 80's processor), for asm.py, with the mnemonics of HP's Assembler ROM.

An instruction names its registers (`r0` to `r77`, octal) and the DRP and ARP instructions that point at them are put
before it every time: `adb r20,r22` is three bytes. `drp` and `arp` may be written alone (`drp r*` takes the number
from R0).

    ldb r20,r22        the register itself         ldb r20,=$7F       a literal
    ldbd r20,r22       memory at the address in r22/r23               ldbd r20,=$8000    memory at the address
    ldbd r20,x22,$100  memory at $100 plus r22/r23 (the sum stays in r2/r3)
    ldbi r20,r22  ldbi r20,=$8000  ldbi r20,x22,$100   the same through a pointer in memory

ST takes the same; CM, AD and SB the first four; ANM (only many bytes) too. An instruction ending in M works from its
register to the next boundary (pairs below r40, eights from there), and its literal is that many bytes, low first:
`ldm r22,=$8000` or `ldm r44,=1,2,3,4`. One value is spread over the bytes.

    pobd r20,+r22  pubd r20,-r22  pomi ...   the stack that r22/r23 points at
    jsb =label     jsb x22,table             jmp/jnz/jzr/... label (within 127 bytes)
    elb r20 (and er, ll, lr, ic, dc, tc, nc, ts, cl); orb r20,r22; xrm r20,r22
    bin bcd sad pad dce ice cle rtn
"""
import re

PLAIN = {"bin": 0x98, "bcd": 0x99, "sad": 0x9A, "dce": 0x9B, "ice": 0x9C, "cle": 0x9D, "rtn": 0x9E, "pad": 0x9F}
JUMPS = ["jmp", "jno", "jod", "jev", "jng", "jps", "jnz", "jzr", "jen", "jez", "jnc", "jcy", "jlz", "jln", "jrz", "jrn"]
UNARY = {"el": 0x80, "er": 0x82, "ll": 0x84, "lr": 0x86, "ic": 0x88, "dc": 0x8A, "tc": 0x8C, "nc": 0x8E, "ts": 0x90,
         "cl": 0x92}
LOGIC = {"or": 0x94, "xr": 0x96}
ARITHMETIC = {"cm": 0xC0, "ad": 0xC2, "sb": 0xC4}
STACK = {"po": 0xE0, "pu": 0xE4}
REGISTER = re.compile(r"[rR]([0-7]{1,2})$")
INDEX = re.compile(r"[xX]([0-7]{1,2})$")


def register(text):
    m = REGISTER.match(text.strip())
    return int(m.group(1), 8) if m else None


def drp(number):
    return [0x40 | number]


def arp(number):
    return [number]


def span(number, many):
    """How many registers an instruction on this one takes."""
    if not many:
        return 1
    return ((number | 7) if number >= 0o40 else (number | 1)) - number + 1


def literal(asm, values, count):
    """`count` bytes from the values after the `=`: one value spread low byte first, or a byte each."""
    values = [values[0][1:]] + values[1:]
    if len(values) == 1 and count > 1:
        v = asm.value(values[0])
        return [(v >> (8 * i)) & 0xFF for i in range(count)]
    if len(values) != count:
        return None
    return [asm.byte(v) for v in values]


def address(asm, text):
    v = asm.word(text)
    return [v & 0xFF, v >> 8]


def with_operand(asm, base, many, mode, dr, rest, modes):
    """LD, ST, CM, AD, SB and AN: `modes` gives the opcode's offset for each way of naming the operand."""
    code = base | (1 if many else 0)
    first = rest[0].strip() if rest else ""
    ar = register(first)
    index = INDEX.match(first)
    if ar is not None and len(rest) == 1:
        key = "reg" + mode
        return drp(dr) + arp(ar) + [code + modes[key]] if key in modes else None
    if index and len(rest) == 2:
        key = "idx" + mode
        if key not in modes:
            return None
        return drp(dr) + arp(int(index.group(1), 8)) + [code + modes[key]] + address(asm, rest[1])
    if first.startswith("="):
        if mode == "":
            data = literal(asm, rest, span(dr, many))
            return drp(dr) + [code + modes["lit"]] + data if data is not None and "lit" in modes else None
        key = "lit" + mode
        if key not in modes or len(rest) != 1:
            return None
        return drp(dr) + [code + modes[key]] + address(asm, first[1:])
    return None


LOAD_MODES = {"reg": 0x00, "regd": 0x04, "lit": 0x08, "regi": 0x0C, "litd": 0x10, "idxd": 0x14, "liti": 0x18,
              "idxi": 0x1C}
ARITHMETIC_MODES = {"reg": 0x00, "lit": 0x08, "litd": 0x10, "regd": 0x18}


def assemble(asm, op, args):
    if op in PLAIN and not args:
        return [PLAIN[op]]
    if op in JUMPS and len(args) == 1:
        return [0xF0 + JUMPS.index(op), asm.relative(args[0], 2)]
    if op in ("arp", "drp") and len(args) == 1:
        base = 0x40 if op == "drp" else 0x00
        if args[0].strip().lower() == "r*":
            return [base | 1]
        number = register(args[0])
        return [base | number] if number is not None and number != 1 else None
    if op == "jsb" and len(args) == 1 and args[0].startswith("="):
        return [0xCE] + address(asm, args[0][1:])
    if op == "jsb" and len(args) == 2 and INDEX.match(args[0].strip()):
        return arp(int(INDEX.match(args[0].strip()).group(1), 8)) + [0xC6] + address(asm, args[1])
    if not args:
        return None
    dr = register(args[0])
    if dr is None:
        return None

    # the address register's stack: po/pu, b/m, d/i, and the sign before the register
    m = re.fullmatch(r"(po|pu)([bm])([di])", op)
    if m and len(args) == 2:
        sign, ar = args[1].strip()[:1], register(args[1].strip()[1:])
        if sign not in "+-" or ar is None:
            return None
        code = STACK[m.group(1)] | (1 if m.group(2) == "m" else 0) | (8 if m.group(3) == "i" else 0)
        return drp(dr) + arp(ar) + [code | (2 if sign == "-" else 0)]

    m = re.fullmatch(r"([a-z]{2})([bm])([di]?)", op)
    if not m:
        return None
    name, many, mode = m.group(1), m.group(2) == "m", m.group(3)
    if name in UNARY and mode == "" and len(args) == 1:
        return drp(dr) + [UNARY[name] | (1 if many else 0)]
    if name in LOGIC and mode == "" and len(args) == 2 and register(args[1]) is not None:
        return drp(dr) + arp(register(args[1])) + [LOGIC[name] | (1 if many else 0)]
    if name in ("ld", "st"):
        return with_operand(asm, 0xA0 if name == "ld" else 0xA2, many, mode, dr, args[1:], LOAD_MODES)
    if name in ARITHMETIC and mode != "i":
        return with_operand(asm, ARITHMETIC[name], many, mode, dr, args[1:], ARITHMETIC_MODES)
    if name == "an" and many and mode != "i":
        # ANM's four opcodes are the odd ones that CM, AD and SB leave: C7, CF, D7, DF
        return with_operand(asm, 0xC6, True, mode, dr, args[1:], ARITHMETIC_MODES)
    return None
