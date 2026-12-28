; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; In the place of the 80-column card's program. apple2.asm calls it at $C302: it tries the four windows on the card's memory
; and its CRTC, fills the card's screen, and shows it for ten frames. A is 0 if all was well.
        cpu 6502
MARK    equ $A5
SET     equ $C0B0               ; the register's number, and which window
REG     equ $C0B1
WINDOW  equ $CC00

        org $C800
        db "V",MARK
run:    ldx #12                 ; a different byte at each end of each window
.write: lda SET,x
        txa
        ora #$A0
        sta WINDOW
        eor #$0F
        sta WINDOW+$1FF
        dex
        dex
        dex
        dex
        bpl .write
        ldx #12
.check: lda SET,x
        txa
        ora #$A0
        cmp WINDOW
        bne .bad
        eor #$0F
        cmp WINDOW+$1FF
        bne .bad
        dex
        dex
        dex
        dex
        bpl .check
        ldy #15
.crtc:  sty SET
        lda registers,y
        sta REG
        dey
        bpl .crtc
        ldy #15                 ; the cursor's place reads back
        sty SET
        lda REG
        cmp registers+15
        bne .bad
        ldx #12
.bank:  lda SET,x
        lda #' '
        ldy #0
.fill:  sta WINDOW,y
        sta WINDOW+$100,y
        iny
        bne .fill
        dex
        dex
        dex
        dex
        bpl .bank
        ldy #0
.text:  lda message,y
        beq .codes
        sta WINDOW,y
        ora #$80                ; and in inverse
        sta WINDOW+80,y
        iny
        bne .text
.codes: ldy #0
.code:  tya
        clc
        adc #$20
        sta WINDOW+160,y
        ora #$80
        sta WINDOW+240,y
        iny
        cpy #64
        bne .code
        bit $C059               ; the monitor shows the card
        lda #133
.outer: ldy #0
.inner: dey
        bne .inner
        sec
        sbc #1
        bne .outer
        bit $C058
        lda #0
        rts
.bad:   lda #1
        rts
; 80 columns of 24 rows of nine lines, and a steady cursor on the last two of them
registers: db $7B,$50,$5E,$2F,$1B,$08,$18,$19,$00,$08,$07,$08,$00,$00,$00,$29
message: db "VITRINE TESTS THE 80 COLUMN CARD",0

        org $CB00
        db "V",MARK
        jmp run

; the characters, 16 bytes each, from the space
        org $CC00
        ds 512,0
        font 16
        ds $D400-$,0
