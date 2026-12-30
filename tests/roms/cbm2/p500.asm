; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the P500: 8K in the place of the KERNAL, and of BASIC's two chips. The VIC takes its letters from
; the character ROM and their codes from the 1K at D000, or, when the 6525 at DE00 says so, both from bank 0.
        cpu 6502
COLOURS equ $D400
VIC     equ $D800
        include "body.asm"

title:  db "P500",0

; Before the text the VIC shows dots and eight sprites from the memory of bank 0, then its other ways with characters.
video:  ldx #$2E
.chip:  lda vic_table,x
        sta VIC,x
        dex
        bpl .chip
        lda #0
        sta YBANK
        sta PTR
        tay
        lda #$C0
.page:  sta PTR+1
.fill:  tya
        eor PTR+1
        sta (PTR),y
        iny
        bne .fill
        lda PTR+1
        clc
        adc #1
        bne .page
        lda #15
        sta YBANK
        ldx #0
.codes: txa
        sta SCREEN,x
        sta SCREEN+$100,x
        sta SCREEN+$200,x
        sta SCREEN+$300,x
        sta COLOURS,x
        sta COLOURS+$100,x
        sta COLOURS+$200,x
        sta COLOURS+$300,x
        inx
        bne .codes
        ldx #0
.mode:  lda ways,x
        beq .end
        sta VIC+17
        lda ways+1,x
        sta VIC+22
        lda ways+2,x
        sta TPI1+6
        lda ways+3,x
        sta VIC+21
        txa
        clc
        adc #4
        pha
        ldy #60
        ldx #0
.wait:  dex
        bne .wait
        dey
        bne .wait
        pla
        tax
        bne .mode
.end:   lda #$1B
        sta VIC+17
        lda #$C8
        sta VIC+22
        ldx #0
.clear: lda #' '
        sta SCREEN,x
        sta SCREEN+$100,x
        sta SCREEN+$200,x
        sta SCREEN+$300,x
        lda #1
        sta COLOURS,x
        sta COLOURS+$100,x
        sta COLOURS+$200,x
        sta COLOURS+$300,x
        inx
        bne .clear
        rts
; the registers 17 and 22, the 6525's control, and the sprites
ways:   db $3B,$C8,$A1,$FF, $3B,$D8,$A1,$FF, $1B,$C8,$A1,0, $1B,$C8,$F1,0, $5B,$C8,$F1,0, $1B,$D7,$F1,0, 0
vic_table: db 40,60,80,70,120,80,160,90,200,100,240,110,30,120,70,130,$C0,$1B,0,0,0,0,$C8,$0C,$14,$FF,0,0,$48,$30,0,0
        db 14,6,2,8,5,7,3,1,10,4,13,12,15,9,11

; the highest line's low byte
video_test: jsr then
        db "VIC LINES 01",0
        lda #0
        sta COUNT
.high:  bit VIC+17
        bpl .high
.line:  lda VIC+18
        beq .line
.more:  sta COUNT
.next:  lda VIC+18
        beq .top
        cmp COUNT
        bne .more
        beq .next
.top:   lda COUNT
        jmp hex

characters: ldx #0
.next:  txa
        sta SCREEN+8*40,x
        sta COLOURS+8*40,x
        inx
        bne .next
        rts

; the row x 40
glyph:  pha
        lda ROW
        asl a
        asl a
        adc ROW
        sta SPOT
        lda #0
        sta SPOT+1
        ldx #3
.twice: asl SPOT
        rol SPOT+1
        dex
        bne .twice
        lda SPOT+1
        ora #hi(SCREEN)
        sta SPOT+1
        ldy COLUMN
        pla
        sta (SPOT),y
        rts

        org $FFFA
        dw nmi
        dw start
        dw irq
