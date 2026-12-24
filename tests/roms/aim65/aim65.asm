; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the AIM 65 and the PC 100: 4K in the monitor's upper half, $F000 to $FFFF. See
; boards6502.asm for what it does. "CHIP" is the 6532's RAM and the display's. The display has letters, not segments:
; the walk writes ABCDEFG and a point at every place. In the place of a
; loudspeaker's tones, the printer burns a line with all its elements.
        cpu 6502
DIGITS  equ 20
WALK    equ 8
LINES   equ 8
KEYA    equ $A480               ; the 6532: lines out, low
KEYDDRA equ $A481
KEYB    equ $A482
KEYDDRB equ $A483
STATUS  equ $A485
TIMER   equ $A497
CHIPRAM equ $A400
DISPRAM equ $AC04
VIAB    equ $A800               ; the system's 6522
VIAA    equ $A801
VIADDRB equ $A802
VIADDRA equ $A803
VIAPCR  equ $A80C               ; CB2 low: the printer's motor
DISPA   equ $AC00               ; the 6520: address, the five displays (low), and the write line (low)
DISPCA  equ $AC01
DISPB   equ $AC02               ; the character, and the cursor (low)
DISPCB  equ $AC03

        org $F000
        include "../common/boards6502.asm"

INIT:   lda #0
        sta DISPCA
        sta DISPCB
        lda #$FF
        sta DISPA
        sta DISPB
        sta KEYDDRA
        sta KEYA
        sta VIADDRA
        lda #$03
        sta VIADDRB
        lda #$04
        sta DISPCA
        sta DISPCB
        lda #$FF
        sta DISPA
        lda #$E0
        sta VIAPCR
        ldx #0
        stx KEYDDRB
        stx VIAA
        stx VIAB
.fill:  txa
        eor #$5A
        sta CHIPRAM,x
        inx
        bpl .fill
.check: dex
        bmi .more
        txa
        eor #$5A
        cmp CHIPRAM,x
        beq .check
        rts
.more:  ldx #$3F
.also:  txa
        eor #$C3
        sta DISPRAM,x
        cmp DISPRAM,x
        bne .out
        dex
        bpl .also
        lda #0
.out:   rts

; ---- the walk's segments, and in the end the six shapes, become characters
SHOW:   sty SEGMENT+4
        cmp #0
        bne .some
        lda #32
        bne .put
.some:  ldy #15                 ; one of the sixteen figures: none of them has a single segment
.find:  cmp shapes,y
        beq .figure
        dey
        bpl .find
        ldy #0                  ; or one segment of the walk
.count: lsr a
        bcs .letter
        iny
        bne .count
.letter: lda letters,y
        bne .put
.figure: lda figures,y
.put:   jsr place
        ldy SEGMENT+4
HIDE:   rts
letters: db "ABCDEFG."

; character A at place X from the left; keeps X
place:  ora #$80
        sta DISPB
        txa
        pha
        lsr a
        lsr a
        tay
        txa
        eor #$03                ; address 0 is a display's rightmost
        and #$03
        ora selects,y
        sta DISPA
        and #$7F
        sta DISPA
        ora #$80
        sta DISPA
        lda #$FF
        sta DISPA
        pla
        tax
        rts
selects: db $F8,$F4,$EC,$DC,$BC

SCAN:   lda lines,x
        sta KEYA
        lda KEYB
        eor #$FF
        rts
lines:  db $FE,$FD,$FB,$F7,$EF,$DF,$BF,$7F

TIMERSTART:
        lda #0
        sta VIAA
        sta VIAB
        lda #$E0
        sta VIAPCR
        lda #50
        sta TIMER
        rts
TIMERDONE:
        lda STATUS
        rts

; The printer's turn: its motor on, and all ten elements.
CLICK:  lda #$C0
        sta VIAPCR
        lda #$FF
        sta VIAA
        sta VIAB
        rts

        org $FFFA
        dw none, start, none
