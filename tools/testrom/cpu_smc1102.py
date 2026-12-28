# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""Suwa Seikosha's SMC1102 and SMC1112, for asm.py; use --scattered. They have a TMS1100's instructions but `tdo`, and those
for the display, the interrupts and the timer. `br` and `call` stay in their page."""
import cpu_tms1000
import cpu_tms1100

scatter = cpu_tms1000.scatter

PLAIN = {name: code for name, code in cpu_tms1100.PLAIN.items() if name != "tdo"} | {
    "tasr": 0x0A, "halt": 0x71, "inten": 0x74, "intdis": 0x75, "intrtn": 0x76, "selin": 0x78, "tmset": 0x7B,
}
COMMONS = [0x7C, 0x7D, 0x72, 0x73]


def assemble(asm, op, args):
    if op == "tsg" and len(args) == 1:
        return [COMMONS[asm.byte(args[0])]]
    return cpu_tms1000.assemble_with(PLAIN, cpu_tms1100.CONSTANT, asm, op, args)
