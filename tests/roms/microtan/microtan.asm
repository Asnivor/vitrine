; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Microtan 65: 2K in the place of TANBUG.
        cpu 6502
        org $F800
        include "body.asm"

        org $FFFA
        dw nmi
        dw start
        dw irq
