# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""Rockwell's B6000, for asm.py: as cpu_b6100.py, but for two opcodes and the address 11."""
import cpu_b6100

scatter = cpu_b6100.scatter

PLAIN = {**cpu_b6100.PLAIN, "sc": 0x3B, "rsc": 0x39}


def assemble(asm, op, args):
    return cpu_b6100.assemble_with(PLAIN, asm, op, args)
