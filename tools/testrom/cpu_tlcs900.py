# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""Toshiba's TLCS-900/H, for asm.py. The target comes first, as Toshiba writes it.

Memory is `($4000)`, `(xhl)`, `(xhl+5)`, `(xhl+a)`, `(xhl+wa)`, `(xhl+)` and `(-xhl)`; the last two go by the operand's size.
Where no register shows the size, the name does: `ld (xhl), 5` is a byte, `ldw` two, and likewise addw, incw, pushw, ldirw.
An address below $10000 takes two bytes. The registers are named as in the listing: a, wa, xwa, qwa, `ra3`, `xhl3`.
"""
import re
import sys

BYTES = ["w", "a", "b", "c", "d", "e", "h", "l"]
WORDS = ["wa", "bc", "de", "hl", "ix", "iy", "iz", "sp"]
LONGS = ["x" + name for name in WORDS]
SUMS = ["add", "adc", "sub", "sbc", "and", "xor", "or", "cp"]
SHIFTS = ["rlc", "rrc", "rl", "rr", "sla", "sra", "sll", "srl"]
CARRIES = ["andcf", "orcf", "xorcf", "ldcf", "stcf"]
BITS = ["res", "set", "chg", "bit", "tset"]
PRODUCTS = ["mul", "muls", "div", "divs"]
BLOCKS = ["ldi", "ldir", "ldd", "lddr", "cpi", "cpir", "cpd", "cpdr"]
CONDITIONS = ["f", "lt", "le", "ule", "ov", "mi", "z", "c", "t", "ge", "gt", "ugt", "nov", "pl", "nz", "nc"]
PLAIN = {"nop": [0], "halt": [5], "di": [6, 7], "reti": [7], "incf": [0x0C], "decf": [0x0D], "ret": [0x0E], "rcf": [0x10],
         "scf": [0x11], "ccf": [0x12], "zcf": [0x13]}
ONE = {"cpl": 0x06, "neg": 0x07, "daa": 0x10, "extz": 0x12, "exts": 0x13, "paa": 0x14, "mirr": 0x16, "unlk": 0x0D}
CONTROLS = {f"{name}{i}": base + i * 4 for base, name in ((0, "dmas"), (16, "dmad"), (32, "dmac"), (34, "dmam")) for i in range(4)}
CONTROLS["intnest"] = 0x3C


def all_registers():
    """Name to (size, whole code)."""
    found = {}
    for number, name in enumerate(WORDS):
        code = 0xE0 + number * 4
        found[name], found["q" + name], found["x" + name] = (1, code), (1, code + 2), (2, code)
        low, high = (name[1], name[0]) if number < 4 else (name + "l", name + "h")
        for offset, part in ((0, low), (1, high), (2, "q" + low), (3, "q" + high)):
            found[part] = (0, code + offset)
    for name, (size, code) in list(found.items()):
        if code < 0xF0:
            for bank in range(4):
                found[("" if name[0] in "qx" else "r") + name + str(bank)] = (size, code - 0xE0 + bank * 16)
    return found


REGISTERS = all_registers()


def bad(asm, text):
    return sys.modules[type(asm).__module__].AsmError(text)  # asm.py is the main program, so it can't be imported


def little(value, size):
    return [value >> (8 * i) & 0xFF for i in range(size)]


def register(text):
    return REGISTERS.get(text.strip().lower())


def short(name):
    for table in (BYTES, WORDS, LONGS):
        if name in table:
            return table.index(name)
    return None


def is_memory(text):
    return text.startswith("(") and text.endswith(")")


def near(asm, value):
    if asm.passno > 1 and not -128 <= value <= 127:
        raise bad(asm, f"{value} is too far")
    return value & 0xFF


def place(asm, text, size, steps=None):
    """The bytes that lead to memory; size 3 is for a target, whose steps for (xhl+) are given apart."""
    inside = text[1:-1].strip().lower()
    up, down = inside.endswith("+"), inside.startswith("-")
    if up or down:
        reg = register(inside.strip("+-"))
        return [(0xC4 if down else 0xC5) + size * 16, reg[1] | (size if steps is None else steps)]
    match = re.fullmatch(r"(\w+)\s*(?:([-+])\s*(.*))?", inside)
    base = register(match.group(1)) if match else None
    if base is None:
        address = asm.value(text[1:-1])
        return [0xC1 + size * 16, *little(address, 2)] if address < 0x10000 else [0xC2 + size * 16, *little(address, 3)]
    if base[0] != 2:
        raise bad(asm, f"{match.group(1)} holds no address")
    number = short(match.group(1))
    if match.group(3) is None:
        return [0x80 + size * 16 + number] if number is not None else [0xC3 + size * 16, base[1]]
    index = register(match.group(3))
    if index is not None:
        return [0xC3 + size * 16, 3 if index[0] == 0 else 7, base[1], index[1]]
    offset = asm.value(match.group(3)) * (-1 if match.group(2) == "-" else 1)
    if number is not None and -128 <= offset <= 127:
        return [0x88 + size * 16 + number, offset & 0xFF]
    return [0xC3 + size * 16, base[1] | 1, *little(offset, 2)]


def with_register(name):
    size, code = REGISTERS[name]
    number = short(name)
    return [0xC8 + size * 16 + number] if number is not None else [0xC7 + size * 16, code]


def condition(args):
    """A condition may come first; without one it is always."""
    if len(args) > 1:
        return CONDITIONS.index(args[0].lower()), args[1]
    return 8, args[0]


def assemble(asm, op, args):
    op = op.lower()
    args = [arg.strip() for arg in args]
    names = [arg.lower() for arg in args]
    regs = [register(arg) for arg in args]
    if op == "ret" and args:
        return [0xB0, 0xF0 + CONDITIONS.index(names[0])]
    if op in PLAIN:
        return PLAIN[op]
    if op == "long":
        return [byte for arg in args for byte in little(asm.value(arg), 4)]
    if op == "ei":
        return [6, asm.value(args[0]) & 7]
    if op == "swi":
        return [0xF8 + (asm.value(args[0]) & 7)]
    if op == "ldf":
        return [0x17, asm.value(args[0]) & 3]
    if op == "retd":
        return [0x0F, *little(asm.value(args[0]), 2)]
    if op in ("jr", "jrl"):
        code, target = condition(args)
        if op == "jr":
            return [0x60 + code, near(asm, asm.value(target) - asm.pc - 2)]
        return [0x70 + code, *little(asm.value(target) - asm.pc - 3, 2)]
    if op == "calr":
        return [0x1E, *little(asm.value(args[0]) - asm.pc - 3, 2)]
    if op == "djnz":
        prefix = with_register(names[0])
        return [*prefix, 0x1C, near(asm, asm.value(args[1]) - asm.pc - len(prefix) - 2)]
    if op in ("jp", "call"):
        code, target = condition(args)
        if code == 8 and not is_memory(target) and register(re.split(r"[-+]", target)[0]) is None:
            address = asm.value(target)
            wide = address >= 0x10000
            return [(0x1A if op == "jp" else 0x1C) + wide, *little(address, 3 if wide else 2)]
        text = target if is_memory(target) else f"({target})"
        return [*place(asm, text, 3), (0xD0 if op == "jp" else 0xE0) + code]
    if op in ("push", "pushw", "pop", "popw"):
        return stack(asm, op, args, names, regs)
    if op == "ex" and names[0] == "f":
        return [0x16]
    if op == "lda":
        size, _ = regs[0]
        return [*place(asm, f"({args[1]})", 3), (0x20 if size == 1 else 0x30) + short(names[0])]
    if op == "ldar":
        size, _ = regs[0]
        return [0xF3, 0x13, *little(asm.value(args[1]) - asm.pc - 4, 2), (0x20 if size == 1 else 0x30) + short(names[0])]
    if op == "ldc":
        control = names[0] in CONTROLS
        return [*with_register(names[1 if control else 0]), 0x2E if control else 0x2F, CONTROLS[names[0 if control else 1]]]
    if op == "link":
        return [*with_register(names[0]), 0x0C, *little(asm.value(args[1]), 2)]
    if op in ONE:
        return [*with_register(names[0]), ONE[op]]
    if op == "mula":  # it is named by the long register
        return [0xD8 + short(names[0]), 0x19]
    if op in ("bs1f", "bs1b"):
        return [*with_register(names[1]), 0x0E if op == "bs1f" else 0x0F]
    if op == "scc":
        return [*with_register(names[1]), 0x70 + CONDITIONS.index(names[0])]
    if op[:4] in ("minc", "mdec"):
        by = int(op[4])
        code = (0x38 if op[:4] == "minc" else 0x3C) + (by >> 1)
        return [*with_register(names[1]), code, *little(asm.value(args[0]) - by, 2)]
    for block in BLOCKS:
        if op in (block, block + "w"):
            base = short(args[-1].strip("()").lower()) if args else 3
            return [0x80 + (16 if op != block else 0) + base, 0x10 + BLOCKS.index(block)]
    if op in ("rld", "rrd"):
        return [*place(asm, args[1], 0), 0x06 if op == "rld" else 0x07]
    if op in CARRIES or op in BITS:
        return bit(asm, op, args, names, regs)
    size = 1 if op[-1] == "w" and op[:-1] in (*SUMS, *SHIFTS, "ld", "inc", "dec") else 0
    if size:
        op = op[:-1]
    if op in SHIFTS:
        return shift(asm, op, args, names, regs, size)
    if op in ("inc", "dec"):
        code = (0x60 if op == "inc" else 0x68) + (asm.value(args[0]) & 7)
        return [*(place(asm, args[1], size) if is_memory(args[1]) else with_register(names[1])), code]
    if op in PRODUCTS:
        return product(asm, op, args, names, regs)
    if op == "ld":
        return load(asm, args, names, regs, size)
    if op == "ex":
        if is_memory(args[0]):
            return [*place(asm, args[0], regs[1][0]), 0x30 + short(names[1])]
        return [*with_register(names[1]), 0xB8 + short(names[0])]
    if op in SUMS:
        return total(asm, SUMS.index(op), args, names, regs, size)
    return None


def stack(asm, op, args, names, regs):
    pops = op.startswith("pop")
    if names[0] in ("sr", "f"):
        return [(0x02 if names[0] == "sr" else 0x18) + pops]
    if regs[0] is not None:
        size, number = regs[0][0], short(names[0])
        if names[0] == "a":
            return [0x14 + pops]
        if size and number is not None:
            return [(0x28 if size == 1 else 0x38) + (0x20 if pops else 0) + number]
        return [*with_register(names[0]), 5 if pops else 4]
    size = op.endswith("w")
    if is_memory(args[0]):
        return [*place(asm, args[0], 3, size), 6 if size else 4] if pops else [*place(asm, args[0], size), 4]
    return [0x0B if size else 0x09, *little(asm.value(args[0]), 2 if size else 1)]


def bit(asm, op, args, names, regs):
    by_a = names[0] == "a"
    code = CARRIES.index(op) if op in CARRIES else BITS.index(op)
    number = 0 if by_a else asm.value(args[0]) & 15
    if is_memory(args[1]):
        lead = place(asm, args[1], 3, 0)
        if op in CARRIES:
            return [*lead, 0x28 + code if by_a else 0x80 + code * 8 + number]
        return [*lead, 0xA8 + number if op == "tset" else 0xB0 + code * 8 + number]
    lead = with_register(names[1])
    if op in CARRIES:
        return [*lead, 0x28 + code] if by_a else [*lead, 0x20 + code, number]
    return [*lead, 0x30 + code, number]


def shift(asm, op, args, names, regs, size):
    code = SHIFTS.index(op)
    if is_memory(args[-1]):
        return [*place(asm, args[-1], size), 0x78 + code]
    if names[0] == "a" and len(args) > 1:
        return [*with_register(names[1]), 0xF8 + code]
    return [*with_register(names[-1]), 0xE8 + code, asm.value(args[0]) & 15]


def product(asm, op, args, names, regs):
    """The target is named by its whole width."""
    code = PRODUCTS.index(op)
    size, whole = regs[0][0] - 1, regs[0][1]
    number = (whole - 0xE0 >> 2) * (2 if size == 0 else 1) + (1 if size == 0 else 0)
    if is_memory(args[1]):
        return [*place(asm, args[1], size), 0x40 + code * 8 + number]
    if regs[1] is not None:
        return [*with_register(names[1]), 0x40 + code * 8 + number]
    return [0xC7 + size * 16, whole, 0x08 + code, *little(asm.value(args[1]), 1 << size)]


def load(asm, args, names, regs, size):
    if is_memory(args[0]):
        if regs[1] is not None:
            width = regs[1][0]
            return [*place(asm, args[0], 3, width), 0x40 + width * 16 + short(names[1])]
        lead = place(asm, args[0], 3, size)
        if is_memory(args[1]):
            return [*lead, 0x16 if size else 0x14, *little(asm.value(args[1][1:-1]), 2)]
        return [*lead, 2 if size else 0, *little(asm.value(args[1]), 1 << size)]
    width, _ = regs[0]
    number = short(names[0])
    if is_memory(args[1]):
        return [*place(asm, args[1], width), 0x20 + number]
    if regs[1] is not None:
        if number is not None:
            return [*with_register(names[1]), 0x88 + number]
        return [*with_register(names[0]), 0x98 + short(names[1])]
    value = little(asm.value(args[1]), 1 << width)
    return [0x20 + width * 16 + number, *value] if number is not None else [*with_register(names[0]), 3, *value]


def total(asm, code, args, names, regs, size):
    if is_memory(args[0]):
        if regs[1] is not None:
            return [*place(asm, args[0], regs[1][0]), 0x88 + code * 16 + short(names[1])]
        return [*place(asm, args[0], size), 0x38 + code, *little(asm.value(args[1]), 1 << size)]
    if is_memory(args[1]):
        return [*place(asm, args[1], regs[0][0]), 0x80 + code * 16 + short(names[0])]
    if regs[1] is not None:
        return [*with_register(names[1]), 0x80 + code * 16 + short(names[0])]
    return [*with_register(names[0]), 0xC8 + code, *little(asm.value(args[1]), 1 << regs[0][0])]
