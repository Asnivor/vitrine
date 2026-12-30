; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Agat-7: 2K in the place of its monitor. Its rows for the memory:
;   2      the 32K card, in slot 4 or 6: both its halves, and that its protection holds
;   3      the language card in slot 2, which is written or read but never both
        cpu 6502
TOP     equ $80
UPPER   equ $C200
ROM_BACK equ $C200
READS   equ $20
SMALL   equ $C0B0
SMALL_ROM equ $C300
        org $F800
        include "body.asm"
        include "picture.asm"

memories: jsr say
        db 0,2,"SLOT ",0
        lda #0
        sta CARD
        ldy #8
        ldx #4
.slot:  txa
        ora #$C0
        sta CARD+1
        sta (CARD),y
        lda (CARD),y
        cmp #8
        beq .found
        inx
        inx
        cpx #8
        bne .slot
.found: txa
        jsr hex
        lda #$80
        ldx #$C0
        jsr region
        sta BAD
        lda #1
        sta $9000
        ldy #9
        sta (CARD),y
        lda #$80
        ldx #$C0
        jsr region
        ora BAD
        sta BAD
        lda #2
        sta $9000
        ldy #$18                ; the first half, protected
        sta (CARD),y
        sta $9000
        lda $9000
        eor #1
        ora BAD
        pha
        jsr then
        db " 8000 TO C0 TWICE ",0
        pla
        jsr verdict
        ldy #0
        sty $9000
        sta (CARD),y
        jsr say
        db 0,3,"SLOT 02 D000 TO FF TWICE ",0
        jmp upper
controls: db 0,1,$40,$41,$FF
title:  db "AGAT-7",0

        org $FFFA
        dw nmi
        dw start
        dw irq
