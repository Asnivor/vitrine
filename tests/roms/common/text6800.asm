; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; Words on a screen of 32 columns at SCREEN, for the test ROMs of the 6800's machines whose codes are ASCII.
CURSOR  equ $80
WHERE   equ $82
SOURCE  equ $84
LIMIT   equ $86
NUMBER  equ $88

; X's text, up to a 0, on row A
line:   stx SOURCE
        tab
        clra
        aslb
        rola
        aslb
        rola
        aslb
        rola
        aslb
        rola
        aslb
        rola
        addb #lo(SCREEN)
        adca #hi(SCREEN)
        staa CURSOR
        stab CURSOR+1
        ldx SOURCE
print:  ldaa 0,x
        beq .end
        inx
        bsr put
        bra print
.end:   rts

; the character A; keeps X and B
put:    stx WHERE
        ldx CURSOR
        staa 0,x
        inx
        stx CURSOR
        ldx WHERE
        rts

; B is 0: GOOD, otherwise FAULT
verdict:
        ldx #t_good
        tstb
        beq print
        ldx #t_fault
        bra print

; X in hexadecimal
hexword:
        stx NUMBER
        ldaa NUMBER
        bsr hex
        ldaa NUMBER+1
; A in hexadecimal; keeps X and B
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
.put:   bra put

; A's lowest five or eight bits as 0 and 1, bit 0 first; keeps X
bits5:  ldab #5
        bra bits8.bits
bits8:  ldab #8
.bits:  staa NUMBER
.bit:   ldaa #'0'
        lsr NUMBER
        adca #0
        bsr put
        decb
        bne .bit
        rts

; the RAM from X to LIMIT, as in ram6800.asm; leaves it clear and says in B whether there was a fault
ramtest:
        stx SOURCE
        clrb
        ldaa #$A5
.fill:  staa 0,x
        adda #$1D
        adca #0
        inx
        cpx LIMIT
        bne .fill
        ldx SOURCE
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
