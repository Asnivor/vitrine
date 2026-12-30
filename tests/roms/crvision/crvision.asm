; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the CreatiVision and its kin: 2K in the place of the BIOS.
        cpu 6502
LINES   equ 4
        org $F800
        include "body.asm"

        org $FFFA
        dw nmi
        dw start
        dw irq
