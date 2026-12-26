; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Altair 680b: 256 bytes in the monitor's place. The terminal, whose program is the
; Heathkit's (heathkit/h19.asm), shows how far the RAM goes, tested as it is found, the straps, and then each key's code.
        cpu 6800
ACIA    equ $F000               ; a 6850: control and status, then the data
STRAPS  equ $F002
AT      equ $10
STACK   equ $00FF

        org $FF00
start:  sei
        lds #STACK
        ldaa #3                 ; a reset, then sixteen clocks to a bit, eight bits and a stop bit
        staa ACIA
        ldaa #$15
        staa ACIA
        ldaa ACIA+1             ; nothing from before counts
        ldx #t_title
        bsr print
        ldx #$0100              ; every byte takes two patterns, up to where one doesn't
.byte:  ldaa #$A5
        staa 0,x
        cmpa 0,x
        bne .end
        coma
        staa 0,x
        cmpa 0,x
        bne .end
        clr 0,x
        inx
        cpx #$8000
        bne .byte
.end:   dex
        stx AT
        ldaa AT
        bsr hex
        ldaa AT+1
        bsr hex
        ldx #t_straps
        bsr print
        ldaa STRAPS
        bsr hex
        ldx #t_done
        bsr print
keys:   ldaa ACIA
        anda #1
        beq keys
        ldaa ACIA+1
        bsr hex
        ldaa #' '
        bsr putc
        bra keys

; X's text up to a 0.
print:  ldaa 0,x
        beq ended
        inx
        bsr putc
        bra print

; A in hexadecimal.
hex:    psha
        lsra
        lsra
        lsra
        lsra
        bsr .digit
        pula
        anda #$0F
.digit: adda #$90
        daa
        adca #$40
        daa
; A to the terminal.
putc:   psha
.wait:  ldaa ACIA
        anda #2
        beq .wait
        pula
        staa ACIA+1
ended:  rts

t_title: db "VITRINE ALTAIR 680 TEST",13,10,"RAM TO ",0
t_straps: db " GOOD",13,10,"STRAPS ",0
t_done: db 13,10,"DONE",13,10,0

        ds $FFF8-$,$FF
        dwbe start,start,start,start
