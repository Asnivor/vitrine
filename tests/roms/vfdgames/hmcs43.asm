; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; For the HMCS43: 16 pages, and the patterns of page 30 at the end.

        cpu hmcs40
START   equ $3C0
TABLE   equ $380
PATTERNS equ 2
        include "hmcs40.inc"

        org $400                ; what the chip has at $780
        ds $15, 0
        dw $1A7                 ; for A and B
