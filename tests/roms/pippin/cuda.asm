; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; Our own program for the Pippin's Cuda, a 68HC05: it holds the processor in reset for a moment, lets it go and does no
; more. The pad and the clock stay quiet.
        cpu 6805
        org $0F00
start:  clr $00
        clr $01
        lda #$02                ; port B: no request to transfer
        sta $01
        lda #$32                ; with the two lines of the VIA's shift register
        sta $05
        lda #$08                ; port C: the processor's reset
        sta $02
        sta $06
        ldx #0
.wait:  decx
        bne .wait
        clr $02
.stay:  bra .stay
        org $1FF6
        dwbe start,start,start,start,start
