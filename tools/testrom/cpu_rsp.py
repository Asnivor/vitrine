# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""Nintendo 64 RSP. Vector operands are v0 to v31, with a final element number."""
import re
import sys

import cpu_vr4300


VECTOR = """
vmulf vmulu vrndp vmulq vmudl vmudm vmudn vmudh
vmacf vmacu vrndn vmacq vmadl vmadm vmadn vmadh
vadd vsub - vabs vaddc vsubc - -
- - - - - vsar - -
vlt veq vne vge vcl vch vcr vmrg
vand vnand vor vnor vxor vnxor - -
vrcp vrcpl vrcph vmov vrsq vrsql vrsqh vnop
""".split()
MEMORY = "bv sv lv dv qv rv pv uv hv fv wv tv".split()
MOVES = {"mfc2": 0, "cfc2": 2, "mtc2": 4, "ctc2": 6}


def assemble(asm, op, args):
    error = sys.modules[type(asm).__module__].AsmError

    def field(text, bits):
        value = asm.value(text)
        if asm.passno == 2 and not 0 <= value < 1 << bits:
            raise error(f"{text} does not fit {bits} bits")
        return value & ((1 << bits) - 1)

    def reg(text, prefix="v"):
        match = re.fullmatch(prefix + r"(\d+)", text.strip().lower())
        if not match or int(match[1]) > 31:
            raise error(f"unknown register {text}")
        return int(match[1])

    if asm.pc % 4:
        raise error("instruction at non-word address")
    if op == "vnop" and not args:
        word = 0x4a000037
    elif op in VECTOR and op != "-" and len(args) in (3, 4):
        fn = VECTOR.index(op)
        element = field(args[3], 4) if len(args) == 4 else 0
        source = field(args[1], 3) if fn >= 48 else reg(args[1])
        word = (0x4a000000 | element << 21 | reg(args[2]) << 16 |
                source << 11 | reg(args[0]) << 6 | fn)
    elif op in MOVES and len(args) in (2, 3):
        control = op in ("cfc2", "ctc2")
        dest = field(args[1], 2) if control else reg(args[1])
        element = field(args[2], 4) if len(args) == 3 else 0
        word = 0x48000000 | MOVES[op] << 21 | reg(args[0], "r") << 16 | dest << 11 | element << 7
    elif op[0] in "ls" and op[1:] in MEMORY and len(args) == 3:
        kind = MEMORY.index(op[1:])
        operand = re.fullmatch(r"(.*)\(([^()]+)\)", args[2])
        if not operand or op == "lwv":
            raise error("expected a supported vector transfer with offset(base)")
        size = (1, 2, 4, 8, 16, 16, 8, 8, 16, 16, 16, 16)[kind]
        offset, remainder = divmod(asm.value(operand[1] or "0"), size)
        if asm.passno == 2 and (remainder or not -64 <= offset < 64):
            raise error("vector transfer offset misaligned or out of range")
        word = ((50 if op[0] == "l" else 58) << 26 | reg(operand[2], "r") << 21 |
                reg(args[0]) << 16 | kind << 11 | field(args[1], 4) << 7 | (offset & 127))
    elif op.startswith("d") or op in ("syscall", "eret", "cache", "sync", "ld", "sd", "lwu") or "1" in op:
        return None
    else:
        return cpu_vr4300.assemble(asm, op, args)
    return word.to_bytes(4, "big")
