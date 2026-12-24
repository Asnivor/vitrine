; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The part of the Apple 1's test ROM in the cassette interface's PROMs. apple1.asm calls it at $C101 where the mark is.
;   the input at rest: the ROM reads the same with the signal as without
;   the output: a low, a middle and a high tone
;   the loops between two characters taken by the display, which is a frame: the processor's speed, with its refresh
;   all 64 characters
        cpu 6502
LOOPS   equ $05
DSP     equ $D012
OUTPUT  equ $C000
INPUT   equ $C080

        org $C100
        db $56                  ; the mark
        ldx #newline-text
        jsr print
        ldy #0
        ldx #rests-text
.input: lda INPUT,y
        cmp $C180,y
        beq .same
        ldx #fault-text
.same:  iny
        bpl .input
        jsr print

        ldx #2
.tone:  lda pitch,x
        ldy #0
.wave:  bit OUTPUT              ; any access turns the output over
        pha
.wait:  sec
        sbc #1
        bne .wait
        pla
        iny
        bne .wave
        dex
        bpl .tone

        ldx #loops-text
        jsr print
        ldx #0
        ldy #0
.loop:  inx
        bne .low
        iny
.low:   bit DSP
        bmi .loop
        tya
        jsr hex
        txa
        jsr hex
        ldx #newline-text
        jsr print

        ldx #$20
.all:   txa
        jsr echo
        inx
        cpx #$60
        bne .all
        ldx #newline-text
print:  lda text,x
        beq return
        jsr echo
        inx
        bne print

hex:    pha
        lsr a
        lsr a
        lsr a
        lsr a
        jsr .digit
        pla
        and #$0F
.digit: ora #$30
        cmp #$3A
        bcc echo
        adc #6
echo:   bit DSP
        bmi echo
        sta DSP
return: rts

pitch:  db $20,$48,$A0
text:
newline: db 13,0
rests:  db "INPUT RESTS",0
fault:  db "INPUT FAULT",0
loops:  db " LOOPS ",0
        ds $C200-$
