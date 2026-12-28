; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; A cartridge for the Intellivision's test: 8K words at 5000h and one word at D000h, the usual places.
        cpu cp1610
SAY     equ $1FF0
        org $5000
        dw $2A55
        pshr r5
        mvi $D000,r0
        cmpi #$D0D0,r0
        bneq .bad
        jsr r5,SAY
        dw $200+70,$100+84
        db "CART GOOD"
        dw 0
        pulr pc
.bad:   jsr r5,SAY
        dw $200+70,$100+84
        db "CART FAULT"
        dw 0
        pulr pc
        ds $7000-$,0
        dw $D0D0
