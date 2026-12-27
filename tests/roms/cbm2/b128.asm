; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the CBM-IIs of 80 columns: 8K in the place of the KERNAL, and of BASIC's two chips.
        cpu 6502
CRTC    equ $D800
        include "body.asm"

title:  db "CBM-II, 80 COLUMNS",0

; The board says which picture it wants: three tables of the 6845's registers. For a moment the screen is inverse, by the
; memory address's bit 13.
video:  ldy #0
        lda TPI2+2
        bpl .low_board
        ldy #32
        bne .chosen
.low_board: and #$40
        bne .chosen
        ldy #16
.chosen: ldx #0
.set:   stx CRTC
        lda tables,y
        sta CRTC+1
        iny
        inx
        cpx #16
        bne .set
        ldx #0
.fill:  txa
        sta SCREEN,x
        sta SCREEN+$100,x
        sta SCREEN+$200,x
        sta SCREEN+$300,x
        sta SCREEN+$400,x
        sta SCREEN+$500,x
        sta SCREEN+$600,x
        sta SCREEN+$700,x
        inx
        bne .fill
        lda #$21                ; the other set of characters
        sta TPI1+6
        jsr pause
        lda #12
        sta CRTC
        lda #$20
        sta CRTC+1
        lda #$31
        sta TPI1+6
        jsr pause
        lda #0
        sta CRTC+1
        ldx #0
        lda #' '
.clear: sta SCREEN,x
        sta SCREEN+$100,x
        sta SCREEN+$200,x
        sta SCREEN+$300,x
        sta SCREEN+$400,x
        sta SCREEN+$500,x
        sta SCREEN+$600,x
        sta SCREEN+$700,x
        inx
        bne .clear
        rts
pause:  ldx #0
        ldy #0
.wait:  dex
        bne .wait
        dey
        bne .wait
        rts
;          0   1  2  3   4  5  6  7 8  9  10 11     for 262 lines, 313 lines, and 367 of the high board
tables: db 127,80,98,10, 31,6,25,28,0,7,$20,7,0,0,0,0
        db 127,80,98,10, 38,1,25,32,0,7,$20,7,0,0,0,0
        db 108,80,87,10, 25,3,25,25,0,13,$20,13,0,0,0,0

; its cursor's place is read back, and the memory after the 25 rows is tried
video_test: jsr then
        db "6845 ",0
        lda #15
        sta CRTC
        lda #$5A
        sta CRTC+1
        eor CRTC+1
        jsr verdict
        lda #0
        sta CRTC+1
        jsr then
        db " RAM ",0
        ldx #47
.cell:  txa
        sta SCREEN+2000,x
        dex
        bpl .cell
        ldx #47
.look:  txa
        eor SCREEN+2000,x
        bne .bad
        dex
        bpl .look
        lda #0
.bad:   jmp verdict

characters: ldx #0
.next:  txa
        sta SCREEN+8*80,x
        inx
        bne .next
        rts

; the row x 80
glyph:  pha
        lda ROW
        asl a
        asl a
        adc ROW
        sta SPOT
        lda #0
        sta SPOT+1
        ldx #4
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
