# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""Intel's MCS-48 (8048, 8049) and UPI-41 (8041, 8042), the instructions that Vitrine's test ROMs use, for asm.py."""
import re

# with n a register's number, and # or > a byte after the instruction: a value, or an address in the same 256
TABLE = {
    "nop": 0x00, "ret": 0x83, "clr a": 0x27, "cpl a": 0x37, "swap a": 0x47, "inc a": 0x17,
    "rr a": 0x77, "rl a": 0xE7, "rrc a": 0x67, "rlc a": 0xF7, "retr": 0x93,
    "movp a,@a": 0xA3, "jmpp @a": 0xB3,
    "clr c": 0x97, "cpl c": 0xA7, "in a,p1": 0x09, "in a,p2": 0x0A, "outl p1,a": 0x39, "outl p2,a": 0x3A,
    "anl p1,#": 0x99, "orl p1,#": 0x89, "anl p2,#": 0x9A, "orl p2,#": 0x8A, "mov a,#": 0x23, "add a,#": 0x03, "anl a,#": 0x53, "orl a,#": 0x43, "xrl a,#": 0xD3,
    "jz >": 0xC6, "jnz >": 0x96, "jc >": 0xF6, "jnc >": 0xE6, "jni >": 0x86,
    "jt0 >": 0x36, "jnt0 >": 0x26, "jt1 >": 0x56, "jnt1 >": 0x46, "jf1 >": 0x76, "ins a,bus": 0x08,
    "outl bus,a": 0x02, "sel rb0": 0xC5, "sel rb1": 0xD5,
    "movd a,p4": 0x0C, "movd p4,a": 0x3C,  # the 8243 expander's, for their PROG strobe
    "movd p5,a": 0x3D, "movd p6,a": 0x3E, "movd p7,a": 0x3F,
    "en i": 0x05, "dis i": 0x15,
    "in a,p0": 0x08, "outl p0,a": 0x90,  # the 8021's, which has a third port and no bus
    # the UPI-41's alone, in the places of some of the 8048's
    "in a,dbb": 0x22, "out dbb,a": 0x02, "jobf >": 0x86, "jnibf >": 0xD6,
}
REGISTERS = {
    "mov a,r": 0xF8, "mov r,a": 0xA8, "mov r,#": 0xB8, "inc r": 0x18, "djnz r,>": 0xE8, "add a,r": 0x68,
    "anl a,r": 0x58, "orl a,r": 0x48, "xrl a,r": 0xD8, "mov a,@r": 0xF0, "movx a,@r": 0x80, "movx @r,a": 0x90, "mov @r,a": 0xA0, "mov @r,#": 0xB0, "inc @r": 0x10, "xrl a,@r": 0xD0, "orl a,@r": 0x40, "anl a,@r": 0x50,
}
JUMPS = {key[:-2] for key in TABLE if key.endswith(" >")}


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
