; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; What the Macintosh Portable and the PowerBook 100 need before their processor may start: our own program for the power
; manager, a 740 (a 6502 and more). It turns the power and the display on, lets the processor go, and gives back each byte
; that the computer hands it with every bit turned round.
        cpu 6502
POWER   equ $E0                 ; a port's data, and then its directions
DATA    equ $E4
CONTROL equ $E8
BUS     equ $EA
        org $E800
start:  sei
        cld
        lda #$7F                ; the system's power, on when low
        sta POWER
        lda #$80
        sta POWER+1
        lda #$04                ; the display
        sta BUS
        lda #$05
        sta BUS+1
        lda #$70                ; the processor's reset and then not; no interrupt, no answer
        sta CONTROL
        lda #$7F
        sta CONTROL+1
        ldx #0
.hold:  dex
        bne .hold
        lda #$72
        sta CONTROL
wait:   bit CONTROL             ; a request?
        bmi wait
        lda DATA
        eor #$FF
        sta DATA
        lda #$FF
        sta DATA+1
        lda #$32                ; answered
        sta CONTROL
.taken: bit CONTROL
        bpl .taken
        lda #0
        sta DATA+1
        lda #$72
        sta CONTROL
        jmp wait
        org $FFF4
        dw start,start,start,start,start,start
