# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""Big-endian MIPS III for the Nintendo 64 cartridge.

Follows Vitrine's R3000 module. No implicit delay slots or scratch register.
li emits a constant pair of instructions for both passes.
"""
import re
import sys


MEMORY = {"lb": 32, "lh": 33, "lw": 35, "lbu": 36, "lhu": 37, "lwu": 39,
          "sb": 40, "sh": 41, "sw": 43, "cache": 47, "ld": 55, "sd": 63}
IMMEDIATE = {"addi": 8, "addiu": 9, "slti": 10, "sltiu": 11, "andi": 12, "ori": 13,
             "xori": 14, "daddi": 24, "daddiu": 25}
ALU = {"addu": 33, "subu": 35, "and": 36, "or": 37, "xor": 38, "nor": 39, "slt": 42,
       "sltu": 43, "dadd": 44, "daddu": 45, "dsub": 46, "dsubu": 47}
SHIFTS = {"sll": 0, "srl": 2, "sra": 3, "dsll": 56, "dsrl": 58, "dsra": 59,
          "dsll32": 60, "dsrl32": 62, "dsra32": 63}
COP = {"mfc0": 0x40000000, "mtc0": 0x40800000, "dmfc0": 0x40200000, "dmtc0": 0x40a00000,
       "mfc1": 0x44000000, "mtc1": 0x44800000, "cfc1": 0x44400000, "ctc1": 0x44c00000}
FLOAT = {"round.w.s": 12, "trunc.w.s": 13, "ceil.w.s": 14, "floor.w.s": 15, "cvt.w.s": 36}
FIXED = {"nop": 0, "syscall": 12, "break": 13, "eret": 0x42000018, "tlbwi": 0x42000002,
         "tlbr": 0x42000001, "tlbp": 0x42000008, "sync": 15}


def assemble(asm, op, args):
    error = sys.modules[type(asm).__module__].AsmError

    def register(text, prefix="r"):
        match = re.fullmatch(prefix + r"(\d+)", text.strip().lower())
        if not match or int(match[1]) > 31:
            raise error(f"unknown register {text}")
        return int(match[1])

    def field(text):
        value = asm.value(text)
        if asm.passno == 2 and not 0 <= value < 32:
            raise error(f"{text} does not fit 5 bits")
        return value & 31

    if asm.pc % 4:
        raise error("instruction at non-word address")
    if op in FIXED and not args:
        words = [FIXED[op]]
    elif op == "word":
        words = [asm.value(a) for a in args]
    elif op == "li" and len(args) == 2:
        dest = register(args[0])
        value = asm.value(args[1]) & 0xffffffff
        words = [0x3c000000 | dest << 16 | value >> 16,
                 0x34000000 | dest << 21 | dest << 16 | value & 0xffff]
    elif op == "lui" and len(args) == 2:
        words = [0x3c000000 | register(args[0]) << 16 | asm.word(args[1])]
    elif op in MEMORY and len(args) == 2:
        operand = re.fullmatch(r"(.*)\(([^()]+)\)", args[1])
        if not operand:
            raise error("expected offset(base)")
        target = field(args[0]) if op == "cache" else register(args[0])
        words = [MEMORY[op] << 26 | register(operand[2]) << 21 | target << 16 | asm.word(operand[1] or "0")]
    elif op in IMMEDIATE and len(args) == 3:
        words = [IMMEDIATE[op] << 26 | register(args[1]) << 21 | register(args[0]) << 16 | asm.word(args[2])]
    elif op in ALU and len(args) == 3:
        dest, left, right = map(register, args)
        words = [left << 21 | right << 16 | dest << 11 | ALU[op]]
    elif op in SHIFTS and len(args) == 3:
        words = [register(args[1]) << 16 | register(args[0]) << 11 | field(args[2]) << 6 | SHIFTS[op]]
    elif op in ("beq", "bne") and len(args) == 3:
        delta = asm.value(args[2]) - asm.pc - 4
        if asm.passno == 2 and (delta % 4 or not -32768 <= delta // 4 <= 32767):
            raise error("branch target misaligned or out of range")
        words = [(4 if op == "beq" else 5) << 26 | register(args[0]) << 21 |
                 register(args[1]) << 16 | (delta // 4) & 0xffff]
    elif op == "jr" and len(args) == 1:
        words = [register(args[0]) << 21 | 8]
    elif op in COP and len(args) == 2:
        dest = register(args[1], "f") if op in ("mfc1", "mtc1") else field(args[1])
        words = [COP[op] | register(args[0]) << 16 | dest << 11]
    elif op in FLOAT and len(args) == 2:
        words = [0x46000000 | register(args[1], "f") << 11 | register(args[0], "f") << 6 | FLOAT[op]]
    else:
        return None
    return b"".join((word & 0xffffffff).to_bytes(4, "big") for word in words)
