; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The picture of an Agat as itself: 32 characters a row, each with its colour, at SCREEN; and its other modes.
SCREEN  equ $1800
clear:  ldx #0
.clear: lda #' '
        sta SCREEN,x
        sta SCREEN+$100,x
        sta SCREEN+$200,x
        sta SCREEN+$300,x
        sta SCREEN+$400,x
        sta SCREEN+$500,x
        sta SCREEN+$600,x
        sta SCREEN+$700,x
        inx
        lda #$27
        sta SCREEN,x
        sta SCREEN+$100,x
        sta SCREEN+$200,x
        sta SCREEN+$300,x
        sta SCREEN+$400,x
        sta SCREEN+$500,x
        sta SCREEN+$600,x
        sta SCREEN+$700,x
        inx
        bne .clear
        bit $C70E
early:  rts

glyph:  pha
        lda #0
        sta SPOT
        lda ROW
        lsr a
        ror SPOT
        lsr a
        ror SPOT
        adc #hi(SCREEN)         ; the carry is clear
        sta SPOT+1
        lda COLUMN
        asl a
        tay
        pla
        sta (SPOT),y
        iny
        cmp #' '                ; the controls' pictures flash, are dark and are inverse
        bcs .plain
        eor #$21
        db $2C                  ; skips the next instruction
.plain: lda #$27
        sta (SPOT),y
        rts

; bytes of all kinds from 4000 on, and the modes, each in the Agat-9's four palettes
modes:  ldy #0
        sty PTR
        lda #$40
        tax
.page:  sta PTR+1
.fill:  tya
        eor PTR+1
        sta (PTR),y
        iny
        bne .fill
        lda PTR+1
        clc
        adc #1
        bpl .page
.palette: txa
        and #3
        lsr a
        ora #$04                ; C058 or C059 for its low bit, C05A or C05B for the other
        asl a
        tay
        txa
        and #1
        beq .low
        iny
.low:   txa
        and #2
        beq .chosen
.chosen: lda $C050,y
        ldy #5
.mode:  lda chosen,y
        sta PTR
        lda #$C7
        sta PTR+1
        sty KEEP
        ldy #0
        lda (PTR),y
        lda #40
.wait:  dey
        bne .wait
        sbc #1
        bne .wait
        ldy KEEP
        dey
        bpl .mode
        inx
        cpx #$44
        bne .palette
        bit $C058
        bit $C05A
        bit $C70E
        rts
chosen: db $20,$21,$22,$23,$A2,$A3
