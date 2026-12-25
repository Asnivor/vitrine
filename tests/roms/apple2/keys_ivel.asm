; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; In the place of the program of the Ivel Ultra's keyboard, a 6802 with a 6821. Each key sends 8 times its line and its bit;
; TTY Lock 71, which also changes the machine's character set, Shift 79 and Control 87.
        cpu 6800
NUMBER  equ $00
HELD    equ $01
TEMP    equ $02
WHERE   equ $04                 ; and 5
SLOT    equ $06                 ; and 7
SET     equ $08                 ; CRA: CA2 low for the Yugoslav characters, high for ASCII
OLD     equ $10                 ; what was held in each line, and Control last
PORTA   equ $4000
CRA     equ $5000
PORTB   equ $6000
CRB     equ $7000
        org $F800
start:  sei
        lds #$7F
        ldx #OLD
.clear: clr 0,x
        inx
        cpx #OLD+16
        bne .clear
        clra
        staa CRA
        staa PORTA              ; all inputs
        staa CRB
        ldaa #$7F
        staa PORTB              ; seven outputs, and Control
        ldaa #$3C
        staa SET
        staa CRA
        ldaa #$34
        staa CRB
scan:   clr NUMBER
        ldx #OLD
        stx SLOT
        ldx #lines
.line:  stx WHERE
        ldx 0,x                 ; a line answers where its address bit is low
        ldaa 0,x
        bsr row
        ldx WHERE
        inx
        inx
        cpx #lines_end
        bne .line
        ldaa PORTB
        oraa #$7F
        bsr row
        bra scan
; sends those of the eight keys in A, low when held, that have gone down since the last time
row:    coma
        ldx SLOT
        tab
        eorb 0,x
        staa 0,x
        stab TEMP
        anda TEMP
        staa HELD
        inx
        stx SLOT
        ldab #8
.key:   lsr HELD
        bcc .up
        ldaa NUMBER
        staa PORTB
        ldaa #$3C
        staa CRB
        ldaa #$34
        staa CRB
        ldaa NUMBER
        cmpa #71
        bne .up
        ldaa SET
        eora #$08
        staa SET
        staa CRA
.up:    inc NUMBER
        decb
        bne .key
        rts
lines:  dwbe $43FE,$43FD,$43FB,$43F7,$43EF,$43DF,$43BF,$437F,$42FF,$41FF
lines_end:
        org $FFF8
        dwbe start
        dwbe start
        dwbe start
        dwbe start
