; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Agat-9 as an Apple II, in the place of the monitor's other version. It copies itself to
; the bank that stands for the Apple's ROM, and there is no way back.
;   2      the banks 14 and 15, which stand for the language card
        cpu 6502
TOP     equ $C0
UPPER   equ $C080
ROM_BACK equ $C082
READS   equ 0
SMALL   equ $C0E0
SMALL_ROM equ $C600
SCREEN  equ $0400
        org $F800
        include "body.asm"

early:  ldy #0
        sty PTR
        lda #$F8
.page:  sta PTR+1
.copy:  lda (PTR),y             ; the ROM is read and the RAM behind it written
        sta (PTR),y
        iny
        bne .copy
        lda PTR+1
        clc
        adc #1
        bne .page
        sta $C0F0
        rts

clear:  ldx #0
        lda #$A0
.clear: sta SCREEN,x
        sta SCREEN+$100,x
        sta SCREEN+$200,x
        sta SCREEN+$300,x
        inx
        bne .clear
        bit $C051
        bit $C052
        bit $C054
        rts

; rows of 40, of which each three share 128 bytes
glyph:  pha
        lda ROW
        lsr a
        and #3
        ora #hi(SCREEN)
        sta SPOT+1
        lda #0
        ror a
        sta SPOT
        lda ROW
        lsr a
        lsr a
        lsr a
        tay
        lda SPOT
.third: dey
        bmi .there
        clc
        adc #40
        bne .third
.there: sta SPOT
        ldy COLUMN
        pla
        cmp #' '
        bcc .plain
        ora #$80
.plain: sta (SPOT),y
        rts

memories: jsr say
        db 0,2,"D000 TO FF ",0
        jmp upper
controls: db $03,$0B,$FF

; both pages of the graphics, and the first with text below, in the four palettes
modes:  ldy #0
        sty PTR
        lda #$20
.page:  sta PTR+1
.fill:  tya
        eor PTR+1
        sta (PTR),y
        iny
        bne .fill
        lda PTR+1
        clc
        adc #1
        cmp #$60
        bne .page
        bit $C050
        ldx #0
.next:  lda shows,x
        beq .end
        tay
        lda $C000,y
        ldy #0
        lda #40
.wait:  dey
        bne .wait
        sbc #1
        bne .wait
        inx
        bne .next
.end:   bit $C051
        rts
shows:  db $54,$55,$53,$54,$59,$5B,$58,$5A,$52,0
title:  db "AGAT-9 APPLE",0

        org $FFFA
        dw nmi
        dw start
        dw irq
