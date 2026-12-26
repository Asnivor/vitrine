; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the SWTPC 6800: 1K in SWTBUG's place. The terminal, whose program is the Heathkit's
; (heathkit/h19.asm), shows:
;   the first 16K of RAM, tested before there is a stack, and how far the RAM goes below the port cards
;   the 16K of RAM at A000
;   the disk card: its controller's track and sector registers, and its two lines, which are low
;   loops counted while the serial card sends a character: the processor's speed
;   and then each key's code
        cpu 6800
RAMSTART equ $0000
RAMEND  equ $4000
ACIA    equ $8004               ; a 6850: control and status, then the data
DRIVE   equ $8014
DISK    equ $8018
HIGH    equ $A000
HIGHEND equ $E000
AT      equ $10
KEPT    equ $12
STACK   equ $00FF

        org $FC00
start:  sei
        include "../common/ram6800.asm"
        lds #STACK
        ldaa #3                 ; a reset, then sixteen clocks to a bit, eight bits and a stop bit
        staa ACIA
        ldaa #$15
        staa ACIA
        ldaa ACIA+1             ; nothing from before counts
        pshb
        ldx #t_title
        jsr print
        ldaa #$40               ; the RAM a K at a time, from 16K on
        clr AT+1
.size:  staa AT
        ldx AT
        ldab #$5A
        stab 0,x
        clr 1,x
        cmpb 0,x
        bne .sized
        adda #4
        cmpa #$80
        bne .size
.sized: deca
        jsr hex
        ldx #t_k
        jsr print
        pulb
        jsr verdict

        ldx #t_high             ; each byte its address's two halves together
        jsr print
        ldx #HIGH
.hfill: stx AT
        ldaa AT
        eora AT+1
        staa 0,x
        inx
        cpx #HIGHEND
        bne .hfill
        clrb
        ldx #HIGH
.hchk:  stx AT
        ldaa AT
        eora AT+1
        cmpa 0,x
        beq .hsame
        ldab #1
.hsame: inx
        cpx #HIGHEND
        bne .hchk
        jsr verdict

        ldx #t_disk
        jsr print
        clrb
        ldaa #$55
        staa DISK+1
        coma
        staa DISK+2
        cmpa DISK+2
        bne .wrong
        coma
        cmpa DISK+1
        bne .wrong
        ldaa DRIVE
        anda #$C0
        beq .right
.wrong: incb
.right: jsr verdict

        ldx #t_loops            ; two characters fill the card: how long the first takes to leave
        jsr print
        ldaa #' '
        jsr putc
        ldx #0
.loops: inx
        ldaa ACIA
        anda #2
        beq .loops
        stx AT
        ldaa AT
        jsr hex
        ldaa AT+1
        jsr hex
        ldx #t_done
        jsr print
keys:   ldaa ACIA
        anda #1
        beq keys
        ldaa ACIA+1
        bsr hex
        ldaa #' '
        bsr putc
        bra keys

; GOOD if B is 0, else FAULT, and a new line.
verdict:
        ldx #t_good
        tstb
        beq print
        ldx #t_fault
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

t_title: db "VITRINE SWTPC 6800 TEST",13,10,"RAM TO ",0
t_k:    db "FF",0
t_high: db "RAM AT A000",0
t_disk: db "DISK CARD",0
t_loops: db "LOOPS",0
t_done: db 13,10,"DONE",13,10,0
t_good: db " GOOD",13,10,0
t_fault: db " FAULT",13,10,0

        ds $FFF8-$,$FF
        dwbe start,start,start,start
