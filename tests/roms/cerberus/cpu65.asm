; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test program for the CERBERUS's W65C02S: the same work as z80.asm, in the 6502's instructions. It
; writes a pattern through the low and high RAM and sums what it reads back; fills the screen with all 256
; characters, whose colours come from their numbers; redraws character 65 once eight 50 Hz interrupts have gone by;
; asks CAT for a tone that does not wait and one that does; lists the first file of the card; counts loops between
; two interrupts and shows the count as four hexadecimal digits; and shows each key pressed in the mailbox.
        cpu 65c02
        org $0205

SCREEN  equ $F800
CHARS   equ $F000
VAR     equ $0400
TICKS   equ VAR                 ; 50 Hz interrupts so far
RESULT  equ VAR+$20
BUF     equ VAR+$10             ; the mailbox's four bytes
PTR     equ $10                 ; zero page: a pointer, a token, the old count and the loop counter
TOK     equ $12
OLD     equ $13
CNT     equ $14
TMP     equ VAR+$0F

start:  sei
        cld
        ldx #$FF
        txs
        lda #lo(handler)        ; this program's own NMI service routine
        sta $FFFA
        lda #hi(handler)
        sta $FFFB
        lda #0
        sta TICKS

        ; memory: a pattern through $0500 and $8600, and the sum of both blocks read back
        ldx #0
fill50: txa
        eor #$5A
        sta $0500,x
        inx
        bne fill50
        ldx #0
fill86: txa
        eor #$A5
        sta $8600,x
        inx
        bne fill86
        lda #0
        sta TMP
        ldx #0
sum50:  lda $0500,x
        clc
        adc TMP
        sta TMP
        inx
        bne sum50
        ldx #0
sum86:  lda $8600,x
        clc
        adc TMP
        sta TMP
        inx
        bne sum86
        lda TMP
        sta RESULT

        ; all 256 characters, twice over and more, across the 1200 cells of the screen
        lda #lo(SCREEN)
        sta PTR
        lda #hi(SCREEN)
        sta PTR+1
        lda #0
        sta TOK
        ldx #4
tokpage:
        ldy #0
tokline:
        lda TOK
        sta (PTR),y
        inc TOK
        iny
        bne tokline
        inc PTR+1
        dex
        bne tokpage
        ldy #0
tokrest:
        lda TOK
        sta (PTR),y
        inc TOK
        iny
        cpy #176
        bne tokrest

        ; character 65 gets another shape once eight interrupts have gone by
w1:     lda TICKS
        cmp #8
        bcc w1
        ldx #7
copyg:  lda newglyph,x
        sta CHARS+65*8,x
        dex
        bpl copyg
w2:     lda TICKS
        cmp #12
        bcc w2

        ; the mailbox: a tone of 400 Hz for 200 ms that waits for CAT
        lda TICKS
        sta RESULT+2
        lda #lo(400)
        sta BUF
        lda #hi(400)
        sta BUF+1
        lda #4
        sta BUF+2
        lda #0
        sta BUF+3
        lda #lo(BUF)
        sta $0203
        lda #hi(BUF)
        sta $0204
        lda #1
        sta $0202
p2:     lda $0202
        cmp #1
        beq p2
        sta RESULT+3
        lda TICKS
        sec
        sbc RESULT+2
        sta RESULT+4
        ; and one of 440 Hz for a second that does not wait for CAT
        lda #lo(440)
        sta BUF
        lda #hi(440)
        sta BUF+1
        lda #20
        sta BUF+2
        lda #0
        sta BUF+3
        lda #lo(BUF)
        sta $0203
        lda #hi(BUF)
        sta $0204
        lda #$7E
        sta $0202
p1:     lda $0202
        cmp #$7E
        beq p1
        sta RESULT+1

        ; the card's directory: open, then the first entry
        lda #5
        sta $0202
p3:     lda $0202
        cmp #5
        beq p3
        sta RESULT+5
        lda #lo(BUF)
        sta $0203
        lda #hi(BUF)
        sta $0204
        lda #6
        sta $0202
p4:     lda $0202
        cmp #6
        beq p4
        sta RESULT+6
        lda BUF
        sta RESULT+7
        lda BUF+1
        sta RESULT+8
        lda BUF+4
        sta RESULT+9

        ; loops counted between two interrupts
wt:     lda TICKS
        sta OLD
wt2:    lda TICKS
        cmp OLD
        beq wt2
        sta OLD
        lda #0
        sta CNT
        sta CNT+1
cnt:    inc CNT
        bne nohi
        inc CNT+1
nohi:   lda TICKS
        cmp OLD
        beq cnt
        lda CNT
        sta RESULT+10
        lda CNT+1
        sta RESULT+11
        lda #lo(SCREEN+29*40+20)
        sta PTR
        lda #hi(SCREEN+29*40+20)
        sta PTR+1
        lda CNT+1
        jsr show
        lda CNT
        jsr show

        ; keys for ever after: show the character at row 30, column 31
forever:
        lda $0200
        beq forever
        lda #0
        sta $0200
        lda $0201
        sta RESULT+12
        sta SCREEN+29*40+30
        jmp forever

; two hexadecimal characters of A at (PTR), and PTR on by two
show:   pha
        lsr a
        lsr a
        lsr a
        lsr a
        jsr nib
        pla
        and #$0F
nib:    ora #$30
        cmp #$3A
        bcc nibput
        clc
        adc #7
nibput: ldy #0
        sta (PTR),y
        inc PTR
        bne nibdone
        inc PTR+1
nibdone:
        rts

handler:
        inc TICKS
        rti

newglyph:
        db $FF,$81,$81,$81,$81,$81,$81,$FF
