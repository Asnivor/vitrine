; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; Words on a screen of COLUMNS at SCREEN, for the test ROMs of the 6809's machines whose codes are ASCII. Each has its
; own `put`, which writes the character A at CURSOR, moves that on, and keeps B, X, Y and U.
; Its variables are names6809.asm's, which goes before anything that uses them.

; X's text, up to a 0, on row A
line:   ldb #COLUMNS
        mul
        addd #SCREEN
        std CURSOR
print:  lda ,x+
        beq .end
        jsr put
        bra print
.end:   rts

; Y is 0: GOOD, otherwise FAULT
verdict:
        ldx #t_good
        cmpy #0
        beq print
        ldx #t_fault
        bra print

; D in hexadecimal, then A
hexword:
        pshs b
        bsr hex
        puls a
hex:    pshs a
        lsra
        lsra
        lsra
        lsra
        bsr .digit
        puls a
        anda #$0F
.digit: adda #'0'
        cmpa #'9'+1
        bcs .put
        adda #7
.put:   jmp put

; the RAM from X to LIMIT, as in ram6809.asm; leaves it clear and adds the faulty words to Y. It can be moved.
ramtest:
        pshs x
        ldd #$A5C3
.fill:  std ,x++
        addd #$1D35
        cmpx LIMIT
        bne .fill
        puls x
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
        cmpx LIMIT
        bne .check
        rts
ramtestend:

t_good: db "GOOD",0
t_fault: db "FAULT",0
