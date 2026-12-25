; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the SYM-1: 4K in the monitor's place, $8000 to $8FFF, whose last page also stands at
; $FF80 as long as the power-on signal isn't taken away. See boards6502.asm for what it does. "CHIP" is the 6532's RAM.
        cpu 6502
DIGITS  equ 6
WALK    equ 8
LINES   equ 4
PADA    equ $A400               ; the 6532
PADDA   equ $A401
PADB    equ $A402
PADDB   equ $A403
STATUS  equ $A405               ; bit 7 when the timer has run out
TIMER   equ $A41F               ; 1024 cycles a step
CHIPRAM equ $A600
BEEPER  equ 6                   ; of the decoder's outputs; 0 to 5 are the digits
IDLE    equ 15

        org $8000
        include "../common/boards6502.asm"

INIT:   lda #$0F
        sta PADB
        sta PADDB
        ldx #0
.fill:  txa
        eor #$5A
        sta CHIPRAM,x
        inx
        bpl .fill
.check: dex
        bmi .good
        txa
        eor #$5A
        cmp CHIPRAM,x
        beq .check
        rts
.good:  lda #0
        rts

HIDE:   lda #0
SHOW:   pha
        lda #0
        sta PADA
        lda #$FF
        sta PADDA
        stx PADB
        pla
        sta PADA
        rts

; Line 0's keys go to PA7, the others' to PB0 to PB2; the columns are PA0 to PA6.
SCAN:   lda #$80
        sta PADDA
        lda rows_a,x
        sta PADA
        lda rows_b,x
        sta PADB
        lda PADA
        eor #$FF
        and #$7F
        pha
        lda #IDLE
        sta PADB
        pla
        rts
rows_a: db $00,$80,$80,$80
rows_b: db $0F,$0E,$0D,$0B

TIMERSTART:
        lda #50
        sta TIMER
        rts
TIMERDONE:
        lda STATUS
        rts

CLICK:  lda LEVEL
        eor #BEEPER^IDLE
        sta LEVEL
        eor #IDLE
        sta PADB
        rts

        org $8FFA
        dw none, start, none
