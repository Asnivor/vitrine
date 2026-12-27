# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""Texas Instruments' TMS1100 (and, but for `comc`, the TMS1400) with its standard instructions, for asm.py; use
--scattered. `br` and `call` stay in their page."""
import cpu_tms1000

scatter = cpu_tms1000.scatter

PLAIN = {
    "mnea": 0x00, "alem": 0x01, "ynea": 0x02, "xma": 0x03, "dyn": 0x04, "iyc": 0x05, "amaac": 0x06, "dman": 0x07,
    "tka": 0x08, "comx": 0x09, "tdo": 0x0A, "comc": 0x0B, "rstr": 0x0C, "setr": 0x0D, "knez": 0x0E, "retn": 0x0F,
    "tay": 0x20, "tma": 0x21, "tmy": 0x22, "tya": 0x23, "tamdyn": 0x24, "tamiyc": 0x25, "tamza": 0x26, "tam": 0x27,
    "saman": 0x3C, "cpaiz": 0x3D, "imac": 0x3E, "mnez": 0x3F, "cla": 0x7F,
}
CONSTANT = {"ldp": (0x10, 4), "ldx": (0x28, 3), "sbit": (0x30, 2), "rbit": (0x34, 2), "tbit1": (0x38, 2),
            "tcy": (0x40, 4), "ynec": (0x50, 4), "tcmiy": (0x60, 4), "ac1ac": (0x70, 4)}


def assemble(asm, op, args):
    return cpu_tms1000.assemble_with(PLAIN, CONSTANT, asm, op, args)
