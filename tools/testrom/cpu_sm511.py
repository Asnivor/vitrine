# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""Sharp's SM511 and SM512, for asm.py; use --scattered. The jumps are as in cpu_sm510.py."""
import cpu_sm510

scatter = cpu_sm510.scatter

PLAIN = {**cpu_sm510.COMMON, "rot": 0x00, "dta": 0x01, "atpl": 0x03, "kta": 0x50, "atl": 0x59, "atx": 0x5C,
         "cend": 0x5D, "tal": 0x5E, "ptw": 0x6D, "rme": 0x6030, "sme": 0x6031, "tmel": 0x6032, "atfc": 0x6033,
         "bdc": 0x6034, "atbp": 0x6035, "clkhi": 0x6036, "clklo": 0x6037}


def assemble(asm, op, args):
    if op == "pre" and len(args) == 1:
        return [0x61, asm.byte(args[0])]
    return cpu_sm510.assemble_common(PLAIN, asm, op, args) or cpu_sm510.assemble_long(asm, op, args, 0x68)
