; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Laser 2001 and the Salora Manager: 16K in the place of BASIC.
        cpu 6502
LINES   equ 12
        org $C000
        include "body.asm"

        org $FFFA
        dw nmi
        dw start
        dw irq
