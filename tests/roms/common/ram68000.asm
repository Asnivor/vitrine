; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; Tests a 68000's RAM before there is a stack or a variable in it, a long word in every D4 bytes (a multiple of four), and
; leaves those clear. A0 is the first address, A1 the one after the last, A6 where to go on. D7 counts the faults and isn't
; cleared. Changes D0 and A2. The words don't repeat, so a stuck address line shows.
ramtest:
        movea.l a0,a2
        move.l #$A5C31D35,d0
.fill:  move.l d0,(a2)
        add.l #$1D35A5C3,d0
        adda.l d4,a2
        cmpa.l a1,a2
        bcs .fill
        movea.l a0,a2
        move.l #$A5C31D35,d0
.check: cmp.l (a2),d0
        beq .good
        addq.w #1,d7
.good:  not.l d0
        move.l d0,(a2)
        cmp.l (a2),d0
        beq .good2
        addq.w #1,d7
.good2: not.l d0
        clr.l (a2)
        add.l #$1D35A5C3,d0
        adda.l d4,a2
        cmpa.l a1,a2
        bcs .check
        jmp (a6)
