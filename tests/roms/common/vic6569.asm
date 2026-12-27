; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; A VIC-II for a 6502's test ROM: waits by its frames and counts loops, then its modes and sprites. The including program
; has VIC and COLOURS (their addresses), SCREEN ($0400 in the VIC's bank), PICTURE (8K at $2000 there), SPRITES (64 bytes
; there), and in page 0 COUNT (two bytes), IRQS (which its interrupts count up) and PTR.
zero:   lda #0
        sta COUNT
        sta COUNT+1
        sta IRQS
        rts
; loops counted until an interrupt
until:  inc COUNT
        bne .low
        inc COUNT+1
        beq .over
.low:   lda IRQS
        beq until
.over:  rts
count:  lda COUNT+1
        jsr hex
        lda COUNT
        jmp hex

frame:  bit VIC+17
        bpl frame
.top:   bit VIC+17
        bmi .top
        rts
frames: jsr frame
        dey
        bne frames
        rts
frame_loops:
        jsr zero
        jsr frame
.high:  inc COUNT
        bne .high_low
        inc COUNT+1
.high_low: bit VIC+17
        bpl .high
.rest:  inc COUNT
        bne .rest_low
        inc COUNT+1
.rest_low: bit VIC+17
        bmi .rest
        jmp count

clear:  ldx #0
.next:  lda #' '
        sta SCREEN,x
        sta SCREEN+$100,x
        sta SCREEN+$200,x
        sta SCREEN+$300,x
        lda #14
        sta COLOURS,x
        sta COLOURS+$100,x
        sta COLOURS+$200,x
        sta COLOURS+$300,x
        inx
        bne .next
        rts

; every character and colour, and a picture at $2000, for four frames in each mode
modes:  ldx #0
.fill:  txa
        sta SCREEN,x
        sta SCREEN+$100,x
        sta SCREEN+$200,x
        sta SCREEN+$300,x
        eor #$5A
        sta COLOURS,x
        sta COLOURS+$100,x
        sta COLOURS+$200,x
        sta COLOURS+$300,x
        inx
        bne .fill
        lda #0
        sta PTR
        lda #hi(PICTURE)
        sta PTR+1
        ldy #0
.dots:  tya
        eor PTR+1
        sta (PTR),y
        iny
        bne .dots
        inc PTR+1
        lda PTR+1
        cmp #hi(PICTURE)+$20
        bne .dots
        ldx #0
.mode:  lda mode_table,x
        beq .end
        sta VIC+17
        lda mode_table+1,x
        sta VIC+22
        lda mode_table+2,x
        sta VIC+24
        ldy #4
        jsr frames
        inx
        inx
        inx
        bne .mode
.end:   lda #$1B
        sta VIC+17
        lda #$C8
        sta VIC+22
        lda #$14
        sta VIC+24
        rts
; the registers $11, $16 and $18: letters, 24 rows of 38, four papers, several colours; dots, and those in several colours
mode_table: db $1B,$C8,$14, $13,$C3,$14, $5B,$C8,$14, $1B,$D8,$14, $3B,$C8,$18, $3B,$D8,$18, 0

; Eight of them, all with the same dots. The first two overlap, behind the letters; each has its colour, and some are
; wide, high, behind the letters or in more colours.
sprites: ldx #62
.stripe: txa
        eor #$A5
        sta SPRITES,x
        dex
        bpl .stripe
        ldx #7
.each:  lda #SPRITES/64
        sta SCREEN+$3F8,x
        lda sprite_x,x
        pha
        txa
        asl a
        tay
        pla
        sta VIC,y
        lda #186
        cpx #2
        bcs .low
        lda #162                ; the fourteenth row
.low:   sta VIC+1,y
        dex
        bpl .each
        lda #$C0
        sta VIC+16
        lda #$18
        sta VIC+23
        lda #$30
        sta VIC+29
        lda #$48
        sta VIC+28
        lda #$A3
        sta VIC+27
        lda #$FF
        sta VIC+21
        rts
sprite_x: db 200,210,30,70,110,170,0,40
