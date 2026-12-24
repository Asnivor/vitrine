; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Apple 1: 256 bytes in the place of the monitor. With tape.asm, in the place of the
; cassette interface's program, and letters.asm. The terminal can only add to its screen, so it writes in order:
;   the title; in hex, the pages of RAM from $0200 and from $E000 and the bytes at fault, each tested with a value and its
;   opposite; what the cassette interface's part finds; then the code of each key as it comes, until ESC, and DONE.
        cpu 6502
PTR     equ $00                 ; variables
END     equ $02
FAULT   equ $03
FROM    equ $04
KBD     equ $D010
KBDCR   equ $D011
DSP     equ $D012
DSPCR   equ $D013
TAPE    equ $C100               ; tape.asm: a mark, then its start
MARK    equ $56
ESC     equ $9B

        org $FF00
start:  cld
        ldx #$FF
        txs
        inx                     ; pages 0 and 1, before anything is kept in them
        ldy #0
.zero:  txa
        sta $00,x
        cmp $00,x
        bne .bad
        eor #$FF
        sta $0100,x
        cmp $0100,x
        beq .good
.bad:   iny
.good:  inx
        bne .zero
        sty FAULT

        lda #$7F                ; the display's seven lines are outputs; then both strobes
        sta DSP
        lda #$A7
        sta KBDCR
        sta DSPCR

        ldx #title-text
        jsr print
        lda #$02
        jsr ram
        lda #$E0
        jsr ram
        lda FAULT
        jsr hexsp
        lda TAPE
        cmp #MARK
        bne keys
        jsr TAPE+1

keys:   lda KBDCR
        bpl keys
        lda KBD
        pha
        jsr hexsp
        pla
        cmp #ESC
        bne keys
        ldx #done-text
        jsr print
        beq keys

; Tests the RAM from page A as far as there is any, and prints the number of pages.
ram:    sta FROM
        sta PTR+1
        ldy #0
        sty PTR
.fill:  tya
        eor PTR+1
        eor #$55
        sta (PTR),y
        cmp (PTR),y
        bne .top
        iny
        bne .fill
        inc PTR+1
        beq .top
        lda PTR+1
        cmp #$C0
        bne .fill
.top:   ldx PTR+1
        stx END
        ldy #0
        lda FROM
        sta PTR+1
.check: lda PTR+1
        cmp END
        beq .print
.byte:  tya
        eor PTR+1
        eor #$55
        cmp (PTR),y
        bne .bad
        eor #$FF
        sta (PTR),y
        cmp (PTR),y
        beq .good
.bad:   inc FAULT
.good:  iny
        bne .byte
        inc PTR+1
        bne .check
.print: sec
        sbc FROM
hexsp:  jsr hex                 ; and a space
        lda #' '
        bne echo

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
echo:   bit DSP                 ; busy until the beam has come to the cursor
        bmi echo
        sta DSP
return: rts

print:  lda text,x
        beq return
        jsr echo
        inx
        bne print

text:
title:  db "VITRINE",13,"PAGES, FAULTS ",0
done:   db "DONE",0

        ds $FFFA-$
        dw start,start,start
