# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""The NMOS 6502's documented instructions, for asm.py. An address known to be below 256 is taken from page zero;
write `abs:` before it for the long form. Names used before they are defined are always long."""
import re

# mode: imm zp zpx zpy izx izy abs abx aby
GROUP1 = {"ora": 0x00, "and": 0x20, "eor": 0x40, "adc": 0x60, "sta": 0x80, "lda": 0xA0, "cmp": 0xC0, "sbc": 0xE0}
G1_MODES = {"izx": 0x01, "zp": 0x05, "imm": 0x09, "abs": 0x0D, "izy": 0x11, "zpx": 0x15, "aby": 0x19, "abx": 0x1D}
OTHERS = {
    "asl": {"acc": 0x0A, "zp": 0x06, "zpx": 0x16, "abs": 0x0E, "abx": 0x1E},
    "rol": {"acc": 0x2A, "zp": 0x26, "zpx": 0x36, "abs": 0x2E, "abx": 0x3E},
    "lsr": {"acc": 0x4A, "zp": 0x46, "zpx": 0x56, "abs": 0x4E, "abx": 0x5E},
    "ror": {"acc": 0x6A, "zp": 0x66, "zpx": 0x76, "abs": 0x6E, "abx": 0x7E},
    "stx": {"zp": 0x86, "zpy": 0x96, "abs": 0x8E},
    "sty": {"zp": 0x84, "zpx": 0x94, "abs": 0x8C},
    "ldx": {"imm": 0xA2, "zp": 0xA6, "zpy": 0xB6, "abs": 0xAE, "aby": 0xBE},
    "ldy": {"imm": 0xA0, "zp": 0xA4, "zpx": 0xB4, "abs": 0xAC, "abx": 0xBC},
    "cpx": {"imm": 0xE0, "zp": 0xE4, "abs": 0xEC},
    "cpy": {"imm": 0xC0, "zp": 0xC4, "abs": 0xCC},
    "inc": {"zp": 0xE6, "zpx": 0xF6, "abs": 0xEE, "abx": 0xFE},
    "dec": {"zp": 0xC6, "zpx": 0xD6, "abs": 0xCE, "abx": 0xDE},
    "bit": {"zp": 0x24, "abs": 0x2C},
    "jmp": {"abs": 0x4C, "ind": 0x6C},
    "jsr": {"abs": 0x20},
}
PLAIN = {
    "brk": 0x00, "php": 0x08, "clc": 0x18, "plp": 0x28, "sec": 0x38, "rti": 0x40, "pha": 0x48, "cli": 0x58,
    "rts": 0x60, "pla": 0x68, "sei": 0x78, "dey": 0x88, "txa": 0x8A, "tya": 0x98, "txs": 0x9A, "tay": 0xA8,
    "tax": 0xAA, "clv": 0xB8, "tsx": 0xBA, "iny": 0xC8, "dex": 0xCA, "cld": 0xD8, "inx": 0xE8, "nop": 0xEA,
    "sed": 0xF8,
}
BRANCH = {"bpl": 0x10, "bmi": 0x30, "bvc": 0x50, "bvs": 0x70, "bcc": 0x90, "bcs": 0xB0, "bne": 0xD0, "beq": 0xF0}

LONG = {}  # (source place) -> the first pass's choice of a long address, which the second keeps


def table(op):
    if op in GROUP1:
        t = {m: GROUP1[op] | c for m, c in G1_MODES.items()}
        if op == "sta":
            del t["imm"]
        return t
    return OTHERS.get(op)


def known(asm, text):
    names = re.findall(r"(?<![\w$%'.])[.A-Za-z_][\w.]*", re.sub(r"'.'", "0", text))
    return all((asm.scope + n if n.startswith(".") else n) in asm.symbols for n in names if n not in ("lo", "hi"))


def assemble(asm, op, args):
    if op in PLAIN and not args:
        return [PLAIN[op]]
    if op in BRANCH and len(args) == 1:
        return [BRANCH[op], asm.relative(args[0], 2)]
    modes = table(op)
    if modes is None or len(args) > 2:
        return None
    if not args or args == ["a"] or args == ["A"]:
        return [modes["acc"]] if "acc" in modes else None
    text = args[0]
    index = args[1].lower() if len(args) == 2 else ""
    if text.startswith("#") and not index:
        return [modes["imm"], asm.byte(text[1:])] if "imm" in modes else None
    m = re.match(r"\((.*),\s*x\s*\)$", text, re.I)
    if m and not index:
        return [modes["izx"], asm.byte(m.group(1))] if "izx" in modes else None
    if re.match(r"\(.*\)$", text) and index == "y" and "izy" in modes:
        return [modes["izy"], asm.byte(text[1:-1])]
    if re.match(r"\(.*\)$", text) and not index and "ind" in modes:
        w = asm.word(text[1:-1])
        return [modes["ind"], w & 0xFF, w >> 8]
    if index not in ("", "x", "y"):
        return None
    long = text.lower().startswith("abs:")
    if long:
        text = text[4:]
    v = asm.value(text)
    if asm.passno == 1:
        LONG[asm.pc] = long or not known(asm, text) or not 0 <= v <= 0xFF
    short, wide = {"": ("zp", "abs"), "x": ("zpx", "abx"), "y": ("zpy", "aby")}[index]
    if short in modes and not LONG.get(asm.pc, True):
        return [modes[short], v & 0xFF]
    if wide in modes:
        w = asm.word(text)
        return [modes[wide], w & 0xFF, w >> 8]
    return [modes[short], asm.byte(text)] if short in modes else None
