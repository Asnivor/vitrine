# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""cpu_arm.py's instructions for an ARM wired for big-endian words, as in the 3DO."""
import cpu_arm


def assemble(asm, op, args):
    code = cpu_arm.assemble(asm, op, args)
    if code is None:
        return None
    return [code[at ^ 3] for at in range(len(code))]
