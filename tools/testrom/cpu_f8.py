# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""The Fairchild F8's instructions, for asm.py, with Fairchild's names: `lr a,5`, `lr k,p`, `li $20`, `bt 4,label`. The
scratchpad's registers are 0 to 11, j, hu and hl, or s, i and d for the one ISAR points to (as it is, then up or down).
DS, which decrements a register, is `dec` here, as `ds` makes space."""

REGISTERS = {"j": 9, "hu": 10, "hl": 11, "s": 12, "i": 13, "d": 14}
MOVES = {"a,ku": 0x00, "a,kl": 0x01, "a,qu": 0x02, "a,ql": 0x03, "ku,a": 0x04, "kl,a": 0x05, "qu,a": 0x06, "ql,a": 0x07,
         "k,p": 0x08, "p,k": 0x09, "a,is": 0x0A, "is,a": 0x0B, "p0,q": 0x0D, "q,dc": 0x0E, "dc,q": 0x0F, "dc,h": 0x10,
         "h,dc": 0x11, "w,j": 0x1D, "j,w": 0x1E}
PLAIN = {"pk": 0x0C, "lm": 0x16, "st": 0x17, "com": 0x18, "lnk": 0x19, "di": 0x1A, "ei": 0x1B, "pop": 0x1C, "inc": 0x1F,
         "nop": 0x2B, "xdc": 0x2C, "clr": 0x70, "am": 0x88, "amd": 0x89, "nm": 0x8A, "om": 0x8B, "xm": 0x8C, "cm": 0x8D,
         "adc": 0x8E}
BYTE = {"li": 0x20, "ni": 0x21, "oi": 0x22, "xi": 0x23, "ai": 0x24, "ci": 0x25, "in": 0x26, "out": 0x27}
WORD = {"pi": 0x28, "jmp": 0x29, "dci": 0x2A}
ON_REGISTER = {"dec": 0x30, "as": 0xC0, "asd": 0xD0, "xs": 0xE0, "ns": 0xF0}
SMALL = {"lisu": (0x60, 7), "lisl": (0x68, 7), "lis": (0x70, 15), "ins": (0xA0, 15), "outs": (0xB0, 15)}
BRANCH = {"bp": 0x81, "bc": 0x82, "bz": 0x84, "br7": 0x8F, "br": 0x90, "bm": 0x91, "bnc": 0x92, "bnz": 0x94,
          "bno": 0x98}


def register(asm, text):
    n = REGISTERS.get(text)
    return n if n is not None else asm.value(text)


def assemble(asm, op, args):
    low = [a.lower() for a in args]
    if op in PLAIN and not args:
        return [PLAIN[op]]
    if op == "lr" and len(args) == 2:
        if ",".join(low) in MOVES:
            return [MOVES[",".join(low)]]
        if low[0] == "a":
            n = register(asm, low[1])
            return [0x40 | n] if 0 <= n < 15 else None
        if low[1] == "a":
            n = register(asm, low[0])
            return [0x50 | n] if 0 <= n < 15 else None
        return None
    if op in ("bt", "bf") and len(args) == 2:
        mask = asm.value(args[0])
        if not 0 <= mask <= (7 if op == "bt" else 15):
            return None
        return [(0x80 if op == "bt" else 0x90) | mask, asm.relative(args[1], 1)]
    if len(args) != 1:
        return None
    if op in ("sr", "sl") and args[0] in ("1", "4"):
        return [0x12 + (op == "sl") + 2 * (args[0] == "4")]
    if op in BYTE:
        return [BYTE[op], asm.byte(args[0])]
    if op in WORD:
        w = asm.word(args[0])
        return [WORD[op], w >> 8, w & 0xFF]
    if op in BRANCH:
        return [BRANCH[op], asm.relative(args[0], 1)]  # counted from the offset itself
    if op in ON_REGISTER:
        n = register(asm, low[0])
        return [ON_REGISTER[op] | n] if 0 <= n < 15 else None
    if op in SMALL:
        base, most = SMALL[op]
        n = asm.value(args[0])
        return [base | n] if 0 <= n <= most else None
    return None
