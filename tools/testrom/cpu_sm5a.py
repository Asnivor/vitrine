# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""Sharp's SM5A, for asm.py; use --scattered. `tr` jumps in its page and `trs` calls the subroutines' page $400; `go` is
`ssr` with a label's page and `tr`, for a jump to another page in the same half."""
import cpu_sm510

scatter = cpu_sm510.scatter
PAGES = cpu_sm510.PAGES

PLAIN = {**cpu_sm510.COMMON, "skip": 0x00, "atr": 0x01, "atbp": 0x03, "tal": 0x50, "ptw": 0x59, "tw": 0x5C,
         "dtw": 0x5D, "comcn": 0x60, "pdtw": 0x61, "rmf": 0x68, "smf": 0x69, "kta": 0x6A,
         "rbm": 0x6B, "comcb": 0x6D}


def assemble(asm, op, args):
    if op == "cend" and not args:
        return [0x5E, 0x00]
    if op == "dta" and not args:
        return [0x5E, 0x04]
    if len(args) == 1:
        if op == "tr":
            return [0x80 | PAGES.place(asm, args[0])]
        if op in ("go", "trs"):
            to = asm.value(args[0])
            if op == "go":
                return [0x70 | to >> 6 & 15, 0x80 | PAGES.places[to & 63]]
            if asm.passno == 2 and to >> 6 != 0x10:
                raise ValueError(f"{args[0]} isn't in the subroutines' page")
            return [0xC0 | PAGES.places[to & 63]]
    return cpu_sm510.assemble_common(PLAIN, asm, op, args)
