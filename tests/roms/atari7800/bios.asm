; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; What stands in for the Atari 7800's ROM: it puts a mark into the RAM, and goes on there to change itself for the cartridge
; and to lock the control register, as the console's own does.
        cpu 6502
        org $F000
start:  sei
        cld
        ldx #$FF
        txs
        lda #2                  ; MARIA on, this ROM still in, nothing locked
        sta $01
        lda #$B1
        sta $27F0
        ldx #stub_end-stub
.copy:  lda stub-1,x
        sta $2300-1,x
        dex
        bne .copy
        jmp $2300
stub:   lda #6                  ; the cartridge
        sta $01
        lda $FFFC
        sta $27F1
        lda #2                  ; and back again, which works until it is locked
        sta $01
        lda $FFFC
        cmp #lo(start)
        bne .bad
        lda $FFFD
        cmp #hi(start)
        bne .bad
        lda #7
        sta $01
        jmp ($FFFC)
.bad:   lda #$BD
        sta $27F0
        lda #7
        sta $01
        jmp ($FFFC)
stub_end:
        org $FFFA
        dw start
        dw start
        dw start
