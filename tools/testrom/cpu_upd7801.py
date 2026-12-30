# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""The uPD7801's instructions, for asm.py, by NEC's names. The registers are v a b c d e h l, the pairs sp b d h (va for push and
pop), and a pair as an address may step: d+ h+ d- h-. The ports and masks are pa pb pc mk mb mc tm0 tm1 s, and the uPD78C06's tmm: `mov` and the
immediate instructions take the first four. `jr` reaches 32 bytes and `jre` 256. `mov a, [word]` has a whole address, and the
names that end in w an address in V's page. An `mvi a` right after another does nothing, and so an `mvi l` or `lxi h`."""

REGISTERS = "v a b c d e h l".split()
PAIRS = {"sp": 0, "b": 1, "d": 2, "h": 3}
ADDRESSES = {"b": 1, "d": 2, "h": 3, "d+": 4, "h+": 5, "d-": 6, "h-": 7}
SPECIALS = "pa pb pc mk mb mc tm0 tm1 s tmm".split()
PLAIN = {
    "nop": [0x00], "hlt": [0x01], "ret": [0x08], "sio": [0x09], "ex": [0x10], "exx": [0x11], "rets": [0x18], "stm": [0x19],
    "table": [0x21], "block": [0x31], "daa": [0x61], "reti": [0x62], "calb": [0x63], "softi": [0x72], "jb": [0x73],
    "skc": [0x48, 0x0A], "skz": [0x48, 0x0C], "sknc": [0x48, 0x1A], "sknz": [0x48, 0x1C], "ei": [0x48, 0x20],
    "di": [0x48, 0x24], "clc": [0x48, 0x2A], "stc": [0x48, 0x2B], "rld": [0x48, 0x38], "rrd": [0x48, 0x39],
}
# The operations, numbered as in an opcode's bits 3 to 6: with a byte, with a register, and with memory by a pair.
IMMEDIATE = "- ani xri ori adinc gti suinb lti adi oni aci offi sui nei sbi eqi".split()
BY_REGISTER = "- ana xra ora addnc gta subnb lta add ona adc offa sub nea sbb eqa".split()
SHIFTS = {"rll": 0x30, "rlr": 0x31, "sll": 0x34, "slr": 0x35}
INTERRUPTS = "f0 ft f1 f2 fs".split()
PAIR_MOVES = {"sspd": 0x0E, "lspd": 0x0F, "sbcd": 0x1E, "lbcd": 0x1F, "sded": 0x2E, "lded": 0x2F, "shld": 0x3E, "lhld": 0x3F}


def assemble(asm, op, args):
    low = [a.lower().replace(" ", "") for a in args]

    def word(text):
        value = asm.word(text)
        return [value & 0xFF, value >> 8]

    def working(text):
        return asm.value(text) & 0xFF

    if op in PLAIN and not args:
        return PLAIN[op]
    if op in ("call", "jmp"):
        return [0x44 if op == "call" else 0x54] + word(args[0])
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
    if op in ("push", "pop") and low[0] in ("va", "b", "d", "h"):
        return [0x48, ("va", "b", "d", "h").index(low[0]) << 4 | (0x0E if op == "push" else 0x0F)]
    if op in ("skit", "sknit"):
        return [0x48, INTERRUPTS.index(low[0]) | (0x10 if op == "sknit" else 0)]
    if op in SHIFTS and low[0] in ("a", "c"):
        return [0x48, SHIFTS[op] | (2 if low[0] == "c" else 0)]
    if op in ("inr", "dcr") and low[0] in ("a", "b", "c"):
        return [(0x40 if op == "inr" else 0x50) | REGISTERS.index(low[0])]
    if op in ("inx", "dcx", "lxi"):
        code = PAIRS[low[0]] << 4 | {"inx": 2, "dcx": 3, "lxi": 4}[op]
        return [code] + (word(args[1]) if op == "lxi" else [])
    if op in ("ldax", "stax"):
        return [(0x28 if op == "ldax" else 0x38) | ADDRESSES[low[0]]]
    if op == "mvix":
        return [0x48 | ADDRESSES[low[0]], asm.byte(args[1])]
    if op in ("ldaw", "staw", "inrw", "dcrw"):
        return [{"ldaw": 0x28, "staw": 0x38, "inrw": 0x20, "dcrw": 0x30}[op], working(args[0])]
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
        if to == "a" and source in REGISTERS[2:]:
            return [0x08 | REGISTERS.index(source)]
        if source == "a" and to in REGISTERS[2:]:
            return [0x18 | REGISTERS.index(to)]
        if to == "a" and source in SPECIALS:
            return [0x4C, 0xC0 | SPECIALS.index(source)]
        if source == "a" and to in SPECIALS:
            return [0x4D, 0xC0 | SPECIALS.index(to)]
        return None
    if op in IMMEDIATE:
        number, value = IMMEDIATE.index(op), asm.byte(args[1])
        if low[0] == "a":
            return [number >> 1 << 4 | 6 | number & 1, value]
        if low[0] in REGISTERS:
            return [0x64, number << 3 | REGISTERS.index(low[0]), value]
        return [0x64, 0x80 | number << 3 | SPECIALS.index(low[0]), value]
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
