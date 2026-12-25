; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; In the place of the Microdisc's EPROM or the Jasmin's ROM: 256 bytes that switch the Oric's own ROM in, from RAM, and
; go there with Y = 1. Each interface's register is the 6522 again for the other, and does no harm there.
        cpu 6502
        org $FF00
start:  sei
        ldx #0
.copy:  lda stub,x
        sta $0400,x
        inx
        cpx #stub_end-stub
        bne .copy
        jmp $0400
stub:   lda #$82                ; the Microdisc: the ROM in, the EPROM out
        sta $0314
        lda #0                  ; the Jasmin: its ROM out
        sta $03FB
        ldy #1
        jmp $C003
stub_end:
        db "EPROM"
        org $FFFA
        dw start
        dw start
        dw start
