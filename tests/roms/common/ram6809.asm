; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; Tests the RAM from RAMSTART to RAMEND on a 6809 before there is a stack or a variable in it, and leaves it clear.
; Y counts the faulty words. Each word is the one before and 1D35h, which repeats after 65536 words only, so a stuck
; address line shows. Then every bit the other way.
        ldy #0
        ldx #RAMSTART
        ldd #$A5C3
.fill:  std ,x++
        addd #$1D35
        cmpx #RAMEND
        bne .fill
        ldx #RAMSTART
        ldd #$A5C3
.check: cmpd ,x
        beq .good
        leay 1,y
.good:  coma
        comb
        std ,x
        cmpd ,x
        beq .good2
        leay 1,y
.good2: coma
        comb
        clr ,x
        clr 1,x
        leax 2,x
        addd #$1D35
        cmpx #RAMEND
        bne .check
