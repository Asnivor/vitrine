; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; A cartridge for the Atari 2600's test, of the kind that Atari made: two banks of 4K, which $1FF8 and $1FF9 switch, and
; the Superchip's 128 bytes of memory, written at $1000 and read at $1080. It tests the memory, goes to the other bank
; and comes back. Its words are in the console's RAM, at TEXT, and the picture has the last colour it set.
        cpu 6502
VSYNC   equ $00
VBLANK  equ $01
WSYNC   equ $02
COLUBK  equ $09
TEXT    equ $90
WRITE   equ $F000
READ    equ $F080
FIRST   equ $1FF8
SECOND  equ $1FF9
OTHER   equ $1000               ; the first bank's code runs a bank higher than it stands here

; ---- the first bank ----
        org $E000
        ds 256,$FF              ; the memory's two ports
first:  sta SECOND              ; goes on at the same place of the second
        org $E200
visit:  ldx #4
.say:   lda ZERO+OTHER,x
        sta TEXT+16,x
        dex
        bpl .say
        jmp back+OTHER
ZERO:   db "ZERO "
        org $E2FD
back:   sta SECOND
        org $EFFC
        dw first+OTHER,first+OTHER

; ---- the second ----
        org $F000
        ds 256,$FF
        nop
        nop
        nop
        jmp start               ; the first bank's reset comes here
start:  sei
        cld
        ldx #0
        txa
.zero:  sta $00,x
        inx
        bne .zero
        ldx #$FF
        txs
        ldx #WORDS_END-WORDS-1
.words: lda WORDS,x
        sta TEXT,x
        dex
        bpl .words
        ldx #127
.fill:  txa
        eor #$5A
        sta WRITE,x
        dex
        bpl .fill
        ldx #127
.check: txa
        eor #$5A
        cmp READ,x
        bne fault
        dex
        bpl .check
        lda #$C6
        bne colour
fault:  lda #'X'
        sta TEXT+4
        lda #$44
colour: sta COLUBK
        jmp away

        org $F1FD
away:   sta FIRST
        org $F300
home:   ldx #4
.say:   lda ONE,x
        sta TEXT+20,x
        dex
        bpl .say
frame:  lda #2
        sta WSYNC
        sta VSYNC
        sta WSYNC
        sta WSYNC
        sta WSYNC
        sta VBLANK
        lsr a
        lsr a
        sta VSYNC
        ldx #37
        jsr lines
        lda #0
        sta VBLANK
        ldx #192
        jsr lines
        lda #2
        sta VBLANK
        ldx #29
        jsr lines
        jmp frame
lines:  sta WSYNC
        dex
        bne lines
        rts

WORDS:  db "RAM OK BANKS    "
        db "          "
WORDS_END:
ONE:    db " ONE "
        org $FFFC
        dw start,start
