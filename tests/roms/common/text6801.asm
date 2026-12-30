; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Words on a screen of COLUMNS at SCREEN, for the test ROMs of the machines with a 6801, a 6803 or an HD6301. Each has its
; own `put`, which writes the character A at CURSOR, moves that on, and keeps B and X. Its variables are names6801.asm's,
; which goes before anything that uses them.

; X's text, up to a 0, on row A
line:   ldab #COLUMNS
        mul
        addd #SCREEN
        std CURSOR
print:  ldaa 0,x
        beq .end
        inx
        jsr put
        bra print
.end:   rts

; B is 0: GOOD, otherwise FAULT
verdict:
        ldx #t_good
        tstb
        beq print
        ldx #t_fault
        bra print

; D in hexadecimal, then A
hexword:
        pshb
        bsr hex
        pula
hex:    psha
        lsra
        lsra
        lsra
        lsra
        bsr .digit
        pula
        anda #$0F
.digit: adda #'0'
        cmpa #'9'+1
        bcs .put
        adda #7
.put:   jmp put

; the RAM from X to LIMIT, as in ram6800.asm; leaves it clear and sets bit 0 of B for a fault
ramtest:
        pshx
        ldaa #$A5
.fill:  staa 0,x
        adda #$1D
        adca #0
        inx
        cpx LIMIT
        bne .fill
        pulx
        ldaa #$A5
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
        cpx LIMIT
        bne .check
        rts

t_good: db "GOOD",0
t_fault: db "FAULT",0
