# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""The instructions of the uPD7810 and its kin (uPD78C11), for asm.py, by NEC's names. As in cpu_upd7801.py, with the sixteen bit
accumulator ea: `lxi ea, word`, `push ea`, `dmov ea, b`, `dadd ea, b`, `ldeax h++`, `mul b`, `div c`. The special registers are
pa pb pc pd pf mkh mkl anm smh sml eom etmm tmm mm mcc ma mb mc mf txb rxb tm0 tm1 zcm: `mov` takes them all, the immediate
instructions those up to tmm. An `mvi a` right after another does nothing, and so an `mvi l` or `lxi h`."""

from cpu_upd7801 import ADDRESSES, BY_REGISTER, IMMEDIATE, PAIR_MOVES, PAIRS, REGISTERS

SPECIALS = {name: index for index, name in enumerate(
    "pa pb pc pd - pf mkh mkl anm smh sml eom etmm tmm - - mm mcc ma mb mc - - mf txb rxb tm0 tm1".split()) if name != "-"}
SPECIALS["zcm"] = 0x28
PLAIN = {
    "nop": [0x00], "exa": [0x10], "exx": [0x11], "jb": [0x21], "block": [0x31], "exh": [0x50], "daa": [0x61], "reti": [0x62],
    "softi": [0x72], "ei": [0xAA], "ret": [0xB8], "rets": [0xB9], "di": [0xBA], "jea": [0x48, 0x28], "calb": [0x48, 0x29],
    "clc": [0x48, 0x2A], "stc": [0x48, 0x2B], "rld": [0x48, 0x38], "rrd": [0x48, 0x39], "nega": [0x48, 0x3A], "hlt": [0x48, 0x3B],
    "table": [0x48, 0xA8], "stop": [0x48, 0xBB],
}
WIDE = "- dan dxr dor daddnc dgt dsubnb dlt dadd don dadc doff dsub dne dsbb deq".split()
SHIFTS = {"slrc": 0x00, "sllc": 0x04, "slr": 0x20, "sll": 0x24, "rlr": 0x30, "rll": 0x34, "mul": 0x2C, "div": 0x3C}
WIDE_SHIFTS = {"dslr": 0xA0, "dsll": 0xA4, "drlr": 0xB0, "drll": 0xB4}
EVENTS = "nmi ft0 ft1 f1 f2 fe0 fe1 fein fad fsr fst er ov - - - an4 an5 an6 an7 sb".split()
FLAGS = {"cy": 0x0A, "hc": 0x0B, "z": 0x0C}
PUSHED = ("v", "b", "d", "h", "ea")
WORD_ADDRESSES = {"d": 2, "h": 3, "d++": 4, "h++": 5, "h+a": 0x0C, "h+b": 0x0D, "h+ea": 0x0E}
INDEXED = {"h+a": 4, "h+b": 5, "h+ea": 6}
BYTE_MOVES = {("a", "eah"): 0x08, ("a", "eal"): 0x09, ("eah", "a"): 0x18, ("eal", "a"): 0x19}
COUNTER_MOVES = {("ea", "ecnt"): 0xC0, ("ea", "ecpt"): 0xC1, ("etm0", "ea"): 0xD2, ("etm1", "ea"): 0xD3}


def assemble(asm, op, args):
    low = [a.lower().replace(" ", "") for a in args]

    def word(text):
        value = asm.word(text)
        return [value & 0xFF, value >> 8]

    def working(text):
        return asm.value(text) & 0xFF

    def added(mode, code):  # "d+5" and "h+5", with a byte
        return [code | (3 if mode[0] == "d" else 7), asm.byte(mode[2:])]

    if op in PLAIN and not args:
        return PLAIN[op]
    if op in ("call", "jmp"):
        return [0x40 if op == "call" else 0x54] + word(args[0])
    if op in PAIR_MOVES:
        return [0x70, PAIR_MOVES[op]] + word(args[0])
    if op == "jr":
        offset = asm.value(args[0]) - (asm.pc + 1)
        if asm.passno == 2 and not -32 <= offset <= 31:
            return None
        return [0xC0 | offset & 0x3F]
    if op == "jre":
        offset = asm.value(args[0]) - (asm.pc + 2)
        if asm.passno == 2 and not -256 <= offset <= 255:
            return None
        return [0x4E | (1 if offset < 0 else 0), offset & 0xFF]
    if op in ("push", "pop") and low[0] in PUSHED:
        return [(0xB0 if op == "push" else 0xA0) | PUSHED.index(low[0])]
    if op in ("skit", "sknit"):
        return [0x48, EVENTS.index(low[0]) | (0x60 if op == "sknit" else 0x40)]
    if op in ("sk", "skn") and low[0] in FLAGS:
        return [0x48, FLAGS[low[0]] | (0x10 if op == "skn" else 0)]
    if op in SHIFTS and low[0] in ("a", "b", "c"):
        return [0x48, SHIFTS[op] | REGISTERS.index(low[0])]
    if op in WIDE_SHIFTS:
        return [0x48, WIDE_SHIFTS[op]]
    if op in ("inr", "dcr") and low[0] in ("a", "b", "c"):
        return [(0x40 if op == "inr" else 0x50) | REGISTERS.index(low[0])]
    if op in ("inx", "dcx") and low[0] == "ea":
        return [0xA8 if op == "inx" else 0xA9]
    if op == "lxi" and low[0] == "ea":
        return [0x44] + word(args[1])
    if op in ("inx", "dcx", "lxi"):
        code = PAIRS[low[0]] << 4 | {"inx": 2, "dcx": 3, "lxi": 4}[op]
        return [code] + (word(args[1]) if op == "lxi" else [])
    if op in ("ldax", "stax"):
        store = op == "stax"
        if low[0] in ADDRESSES:
            return [(0x38 if store else 0x28) | ADDRESSES[low[0]]]
        if low[0] in INDEXED:
            return [(0xB8 if store else 0xA8) | INDEXED[low[0]]]
        return added(low[0], 0xB8 if store else 0xA8)
    if op in ("ldeax", "steax"):
        code = 0x90 if op == "steax" else 0x80
        if low[0] in WORD_ADDRESSES:
            return [0x48, code | WORD_ADDRESSES[low[0]]]
        return [0x48] + added(low[0], code | 8)
    if op == "dmov":
        if tuple(low) in COUNTER_MOVES:
            return [0x48, COUNTER_MOVES[tuple(low)]]
        return [0xA4 | PAIRS[low[1]]] if low[0] == "ea" else [0xB4 | PAIRS[low[0]]]
    if op == "mvix":
        return [0x48 | ADDRESSES[low[0]], asm.byte(args[1])]
    if op in ("ldaw", "staw", "inrw", "dcrw"):
        return [{"ldaw": 0x01, "staw": 0x63, "inrw": 0x20, "dcrw": 0x30}[op], working(args[0])]
    if op == "mviw":
        return [0x71, working(args[0]), asm.byte(args[1])]
    if op == "bit":
        return [0x58 | asm.value(args[0]) & 7, working(args[1])]
    if op == "mvi" and low[0] in REGISTERS:
        return [0x68 | REGISTERS.index(low[0]), asm.byte(args[1])]
    if op == "mov":
        to, source = low
        if source.startswith("["):
            return [0x70, 0x68 | REGISTERS.index(to)] + word(args[1].strip()[1:-1])
        if to.startswith("["):
            return [0x70, 0x78 | REGISTERS.index(source)] + word(args[0].strip()[1:-1])
        if (to, source) in BYTE_MOVES:
            return [BYTE_MOVES[to, source]]
        if to == "a" and source in REGISTERS[2:]:
            return [0x08 | REGISTERS.index(source)]
        if source == "a" and to in REGISTERS[2:]:
            return [0x18 | REGISTERS.index(to)]
        if to == "a" and source in SPECIALS:
            return [0x4C, 0xC0 | SPECIALS[source]]
        if source == "a" and to in SPECIALS:
            return [0x4D, 0xC0 | SPECIALS[to]]
        return None
    if op in ("eadd", "esub") and low[1] in ("a", "b", "c"):
        return [0x70, (0x40 if op == "eadd" else 0x60) | REGISTERS.index(low[1])]
    if op in WIDE:
        return [0x74, 0x80 | WIDE.index(op) << 3 | 4 | PAIRS[low[1]]]
    if op in IMMEDIATE:
        number, value = IMMEDIATE.index(op), asm.byte(args[1])
        if low[0] == "a":
            return [number >> 1 << 4 | 6 | number & 1, value]
        if low[0] in REGISTERS:
            return [0x74, number << 3 | REGISTERS.index(low[0]), value]
        special = SPECIALS[low[0]]
        return [0x64, (special & 8) << 4 | number << 3 | special & 7, value]
    if op == "mvi" and low[0] in SPECIALS:
        special = SPECIALS[low[0]]
        return [0x64, (special & 8) << 4 | special & 7, asm.byte(args[1])] if special < 0x10 else None
    if op.endswith("w") and op[:-1] in IMMEDIATE and IMMEDIATE.index(op[:-1]) & 1:
        return [IMMEDIATE.index(op[:-1]) >> 1 << 4 | 5, working(args[0]), asm.byte(args[1])]
    if op in BY_REGISTER:
        number = BY_REGISTER.index(op)
        if low[0] == "a":
            return [0x60, 0x80 | number << 3 | REGISTERS.index(low[1])]
        if low[1] == "a":
            return [0x60, number << 3 | REGISTERS.index(low[0])]
        return None
    if op.endswith("w") and op[:-1] in BY_REGISTER:
        return [0x74, 0x80 | BY_REGISTER.index(op[:-1]) << 3, working(args[0])]
    if op.endswith("x") and op[:-1] in BY_REGISTER:
        return [0x70, 0x80 | BY_REGISTER.index(op[:-1]) << 3 | ADDRESSES[low[0]]]
    return None
