# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""Sharp's SM510, for asm.py; use --scattered. `t` jumps in its page, `tl` anywhere and `tml` calls a page from 0 to 3 of
any chapter. A page's last place can't be reached."""
from shift_counter import Pages


def following(place):
    after = place >> 1 | (0x20 if (place >> 1 ^ place) & 1 == 0 else 0)
    return after or 0x3F


PAGES = Pages(64, following)
scatter = PAGES.scatter

# what the SM510, SM511 and SM5A have alike
COMMON = {"sbm": 0x02, "add": 0x08, "add11": 0x09, "coma": 0x0A, "exbla": 0x0B, "tb": 0x51, "tc": 0x52, "tam": 0x53,
          "tis": 0x58, "ta0": 0x5A, "tabl": 0x5B, "wr": 0x62, "ws": 0x63, "incb": 0x64, "idiv": 0x65, "rc": 0x66,
          "sc": 0x67, "decb": 0x6C, "rtn0": 0x6E, "rtn1": 0x6F}
PLAIN = {**COMMON, "skip": 0x00, "atbp": 0x01, "atpl": 0x03, "atl": 0x59, "cend": 0x5D, "tal": 0x5E, "atfc": 0x60,
         "atr": 0x61, "tf1": 0x68, "tf4": 0x69, "kta": 0x6A, "rot": 0x6B, "bdc": 0x6D}
# with a number: the opcode and how many bits it has
NUMBER = {"rm": (0x04, 2), "sm": (0x0C, 2), "exc": (0x10, 2), "exci": (0x14, 2), "lda": (0x18, 2), "excd": (0x1C, 2),
          "lax": (0x20, 4), "adx": (0x30, 4), "tmi": (0x54, 2)}


def assemble_common(plain, asm, op, args):
    if op in plain and not args:
        code = plain[op]
        return [code >> 8, code & 0xFF] if code > 0xFF else [code]
    if len(args) != 1:
        return None
    if op == "lbl":
        return [0x5F, asm.byte(args[0])]
    if op in NUMBER:
        code, bits = NUMBER[op]
        value = asm.byte(args[0])
        if value >> bits:
            raise ValueError(f"{args[0]} has more than {bits} bits")
        return [code | value]
    return None


def assemble_long(asm, op, args, call):
    """`t`, `tl` and `tml`, whose opcode is `call`."""
    if len(args) != 1:
        return None
    if op == "t":
        return [0x80 | PAGES.place(asm, args[0])]
    if op not in ("tl", "tml"):
        return None
    to = asm.value(args[0])
    page, chapter = to >> 6 & 15, to >> 10
    if op == "tml" and asm.passno == 2 and page > 3:
        raise ValueError(f"{args[0]} is in page {page}, and tml reaches the first four")
    return [(call | page & 3) if op == "tml" else 0x70 | page, chapter << 6 | PAGES.places[to & 63]]


def assemble(asm, op, args):
    return assemble_common(PLAIN, asm, op, args) or assemble_long(asm, op, args, 0x7C)
