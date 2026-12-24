; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; Tests the RAM from RAMSTART to RAMEND on a 6800 before there is a stack or a variable in it, and leaves it clear.
; Bit 0 of B: a fault. Each byte is the one before and 1Dh, and one for a carry: it repeats after 255, so a stuck
; address line shows. Then every bit the other way.
        clrb
        ldaa #$A5
        ldx #RAMSTART
.fill:  staa 0,x
        adda #$1D
        adca #0
        inx
        cpx #RAMEND
        bne .fill
        ldaa #$A5
        ldx #RAMSTART
.check: cmpa 0,x
        beq .good
        orab #1
.good:  coma
        staa 0,x
        cmpa 0,x
        beq .good2
        orab #1
.good2: coma
        clr 0,x
        adda #$1D
        adca #0
        inx
        cpx #RAMEND
        bne .check
