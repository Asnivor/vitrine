; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; For the HMCS44A and 45A: 32 pages, and the patterns of pages 61 and 62 at the end.

        cpu hmcs40
START   equ $7C0
TABLE   equ $740
PATTERNS equ 7
        include "hmcs40.inc"

        org $800                ; what the chip has at $F40
        ds $15, 0
        dw $1A7                 ; for A and B
