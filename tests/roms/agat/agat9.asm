; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Agat-9: 2K in the place of its monitor. Its rows for the memory:
;   2      its own banks from 6 on, through the window at 8000: a quarter of each, and that no two are the same
;   3      the cards of 128K in slots 2 to 4
;   4      the banks 6 and 7 above D000, in the monitor's place
        cpu 6502
TOP     equ $C0
UPPER   equ $C080
ROM_BACK equ $C081
READS   equ 0
SMALL   equ $C0E0
SMALL_ROM equ $C600
        org $F800
        include "body.asm"
        include "picture.asm"

memories: jsr say
        db 0,2,"BANKS 06 TO 0F ",0
        lda #$C1
        ldx #$46
        ldy #$50
        jsr banks
        jsr verdict
        sta $C144
        jsr say
        db 0,3,"CARDS ",0
        lda #$C2
.card:  sta CARD+1
        ldy #$C0
        sty CARD
        ldx #0
        lda #1                  ; is there memory of a card's own?
        sta $8000
        txa
        tay
        sta (CARD),y
        lda #2
        sta $8000
        ldy #$80                ; its window off
        sty CARD
        ldy #0
        sty CARD
        ldy #$40
        sta (CARD),y
        lda $8000
        cmp #1
        bne .none
        lda CARD+1
        and #15
        jsr hex
        lda CARD+1
        ldx #$C0
        ldy #$D0
        jsr banks
        ldy #$40
        sta (CARD),y
        pha
        jsr then
        db " ",0
        pla
        jsr verdict
        jsr then
        db " ",0
        ldx CARD+1
        inx
        txa
        cmp #$C5
        bne .card
        beq .upper
.none:  jsr then
        db "NO MORE",0
.upper: jsr say
        db 0,4,"D000 TO FF ",0
        jmp upper
controls: db $03,$0B,$FF
title:  db "AGAT-9",0

; the banks at the window 8000 that the page A's registers X to Y choose: A is 0 if they are good
banks:  sta CARD+1
        stx MARK
        sty COUNT
        lda #0
        sta CARD
        sta BAD
.test:  ldy MARK
        sta (CARD),y
        lda #$80
        ldx #$88
        jsr region
        ora BAD
        sta BAD
        lda MARK
        sta $8000
        inc MARK
        lda MARK
        cmp COUNT
        bne .test
.look:  dec MARK
        ldy MARK
        sta (CARD),y
        cpy $8000
        beq .own
        inc BAD
.own:   tya
        and #15
        beq .end
        cpy #$46
        bne .look
.end:   lda BAD
        rts

        org $FFFA
        dw nmi
        dw start
        dw irq
