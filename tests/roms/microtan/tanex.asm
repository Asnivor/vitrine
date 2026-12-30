; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The same program for the TANEX's ROMs: the Micron's monitor, which is only 1K, goes on with the one at $F000.
        cpu 6502
        org $F000
        include "body.asm"

        org $F7F7
        jmp nmi
        jmp irq
        jmp start
