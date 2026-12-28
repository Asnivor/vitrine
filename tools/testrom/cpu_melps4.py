# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""Mitsubishi's MELPS 4, for asm.py; use --scattered, which puts each word's low byte first as the files have it. Words of
nine bits: addresses and --size count words. The mnemonics are Mitsubishi's. `b` stays in its page of 128 words, but from
a subroutine it goes to the page 3; `bm` calls the page 2. A jump with `sp` before it isn't known here.
`add` is A, as `a` is a register's name elsewhere."""

ADDRESSES_WORDS = True

PLAIN = {
    "nop": 0x000, "ba": 0x001, "iny": 0x002, "dey": 0x003, "di": 0x004, "ei": 0x005, "ru": 0x006, "su": 0x007, "tabe": 0x009,
    "am": 0x00A, "ose": 0x00B, "tya": 0x00C, "cma": 0x00F, "cls": 0x010, "clds": 0x011, "cld": 0x013, "rd": 0x014, "sd": 0x015,
    "rl": 0x018, "rr": 0x019, "teab": 0x01A, "osab": 0x01B, "tba": 0x01C, "tay": 0x01D, "tab": 0x01E, "seam": 0x026,
    "szd": 0x02B, "szc": 0x02F, "amc": 0x043, "rt": 0x044, "rts": 0x045, "rti": 0x046, "rc": 0x048, "sc": 0x049, "amcs": 0x053,
    "iak": 0x057, "ofa": 0x081, "snz1": 0x082, "snz2": 0x083, "oga": 0x084, "t2ab": 0x085, "tva": 0x086, "tab2": 0x08A,
    "iaf": 0x08C,
}
NUMBER = {"sey": (0x030, 15), "sp": (0x070, 15), "add": (0x0A0, 15), "la": (0x0B0, 15), "szb": (0x020, 3), "sb": (0x04C, 3),
          "szk": (0x058, 3), "rb": (0x05C, 3), "xam": (0x060, 3), "tam": (0x064, 3), "xamd": (0x068, 3), "xami": (0x06C, 3),
          "lcps": (0x040, 1), "lz": (0x04A, 1), "ias": (0x054, 1)}


def assemble(asm, op, args):
    if op in PLAIN and not args:
        return [PLAIN[op]]
    if op in NUMBER and args:
        code, most = NUMBER[op]
        number = asm.value(args[0])
        if asm.passno == 2 and not 0 <= number <= most:
            raise ValueError(f"{op} doesn't take {number}")
        return [code | number & most]
    if op == "lxy":
        x, y = (asm.value(a) for a in args)
        return [0x0C0 | (x & 3) << 4 | y & 15]
    if op in ("b", "bm"):
        to = asm.value(args[0])
        here = asm.pc >> 7
        pages = [2] if op == "bm" else [here, 3] if here in (2, 3) else [here]
        if asm.passno == 2 and to >> 7 not in pages:
            raise ValueError(f"{op} can't reach {args[0]}")
        return [(0x180 if op == "b" else 0x100) | to & 0x7F]
    return None


def scatter(rom):
    return b"".join(bytes([rom[at + 1], rom[at] & 1]) for at in range(0, len(rom), 2))
