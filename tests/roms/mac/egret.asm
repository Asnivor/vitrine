; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; What a Macintosh needs before its processor may start: our own program for the Egret, a 68HC05 in the LC and LC II. It
; turns the sound up, lets the processor go and does no more; the keys, the mouse and the clock stay quiet.
        cpu 6805
        org $0F00
start:  lda #$C0                ; port B: the volume's clock and data
        sta $05
        lda #$10                ; port A: its latch
        sta $04
        clr $00
        clr $01
        lda #$08                ; port C: the processor's reset
        sta $02
        sta $06
        lda #$E2                ; as loud as it goes, the lowest bit first
        ldx #8
.bit:   lsra
        bclr 6,$01
        bcc .low
        bset 6,$01
.low:   bset 7,$01
        bclr 7,$01
        decx
        bne .bit
        bset 4,$00
        clr $02
.stay:  bra .stay
        org $1FF6
        dwbe start,start,start,start,start
