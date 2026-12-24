# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""Intel's MCS-48 (8048, 8049), the instructions that Vitrine's test ROMs use, for asm.py."""
import re

# with n a register's number, and # or > a byte after the instruction: a value, or an address in the same 256
TABLE = {
    "nop": 0x00, "ret": 0x83, "clr a": 0x27, "cpl a": 0x37, "inc a": 0x17, "rr a": 0x77, "rl a": 0xE7, "rrc a": 0x67,
    "clr c": 0x97, "in a,p1": 0x09, "in a,p2": 0x0A, "outl p1,a": 0x39, "outl p2,a": 0x3A, "anl p2,#": 0x9A,
    "orl p2,#": 0x8A, "mov a,#": 0x23, "add a,#": 0x03, "anl a,#": 0x53, "orl a,#": 0x43, "xrl a,#": 0xD3,
    "jz >": 0xC6, "jnz >": 0x96, "jc >": 0xF6, "jnc >": 0xE6, "jni >": 0x86,
}
REGISTERS = {
    "mov a,r": 0xF8, "mov r,a": 0xA8, "mov r,#": 0xB8, "inc r": 0x18, "djnz r,>": 0xE8, "add a,r": 0x68,
    "anl a,r": 0x58, "orl a,r": 0x48, "xrl a,r": 0xD8, "mov a,@r": 0xF0, "mov @r,a": 0xA0, "xrl a,@r": 0xD0,
}
JUMPS = {"jz", "jnz", "jc", "jnc", "jni"}


def near(asm, text):
    v = asm.value(text)
    if asm.passno == 2 and (v ^ (asm.pc + 1)) & ~0xFF:
        raise ValueError(f"{text} isn't in the same 256 bytes")
    return v & 0xFF


def assemble(asm, op, args):
    if op in ("jmp", "call") and len(args) == 1:
        v = asm.value(args[0])
        return [(0x04 if op == "jmp" else 0x14) | (v >> 8 & 7) << 5, v & 0xFF]
    if re.fullmatch("jb[0-7]", op) and len(args) == 1:
        return [0x12 | int(op[2]) << 5, near(asm, args[0])]
    if op in JUMPS and len(args) == 1:
        return [TABLE[op + " >"], near(asm, args[0])]
    if op == "djnz":
        return [REGISTERS["djnz r,>"] | int(args[0][1]), near(asm, args[1])]
    shape, number, more = [], 0, []
    for a in args:
        low = a.lower()
        if m := re.fullmatch(r"(@?)r([0-7])", low):
            number = int(m.group(2))
            shape.append(m.group(1) + "r")
        elif a.startswith("#"):
            shape.append("#")
            more = [asm.byte(a[1:])]
        else:
            shape.append(low)
    key = f"{op} {','.join(shape)}".strip()
    if key in TABLE:
        return [TABLE[key]] + more
    return [REGISTERS[key] | number] + more if key in REGISTERS else None
