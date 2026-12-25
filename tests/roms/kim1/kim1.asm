; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the KIM-1: 2K in the place of both 6530s' ROMs, $1800 to $1FFF. See boards6502.asm for
; what it does. "CHIP" is the two 6530s' own RAM; the sound is on the application connector's PA0.
        cpu 6502
DIGITS  equ 6
WALK    equ 7
LINES   equ 3
USERA   equ $1700               ; the user's 6530
USERDDR equ $1701
TIMER   equ $1707               ; written: 1024 cycles a step; read: bit 7 when it has run out
SAD     equ $1740
PADD    equ $1741
SBD     equ $1742
PBDD    equ $1743
CHIPRAM equ $1780

        org $1800
        include "../common/boards6502.asm"

INIT:   lda #$01
        sta USERDDR
        lda #$1F
        sta PBDD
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
        lda #0                  ; the last digit's segments must not show on this one
        sta SAD
        lda #$7F
        sta PADD
        txa                     ; the digits are the decoder's outputs 4 to 9
        clc
        adc #4
        asl a
        sta SBD
        pla
        sta SAD
        rts

SCAN:   lda #0
        sta PADD
        txa
        asl a
        sta SBD
        lda SAD
        eor #$FF
        and #$7F
        rts

TIMERSTART:
        lda #50
        sta TIMER
        rts
TIMERDONE:
        lda TIMER
        rts

CLICK:  lda LEVEL
        eor #1
        sta LEVEL
        sta USERA
        rts

        org $1FFA
        dw none, start, none
