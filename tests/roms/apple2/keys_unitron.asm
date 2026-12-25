; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; In the place of the program of the Unitron's keyboard, a 6504. Each key sends 10 times its line and its bit; Control, Shift and
; Repeat 90 to 92.
        cpu 6502
NUMBER  equ $01
HELD    equ $02
WHERE   equ $04                 ; and 5: the lines are read by the address
OLD     equ $10
        org $1800
start:  sei
        cld
        ldx #$FF
        txs
        lda #0
        ldx #$1F
.clear: sta OLD,x
        dex
        bpl .clear
scan:   lda #0
        sta NUMBER
        tax
        lda #1
        sta WHERE
        lda #$08
        sta WHERE+1
.line:  ldy #0
        lda (WHERE),y
        ldy #8
        jsr row
        lda WHERE+1
        ora #$02                ; the last two of them
        sta WHERE+1
        ldy #0
        lda (WHERE),y
        ora #$FC
        ldy #2
        jsr row
        lda WHERE+1
        and #$FD
        asl WHERE
        bcc .same
        lda #$09
.same:  sta WHERE+1
        lda NUMBER
        cmp #90
        bne .line
        lda $0A00               ; the keys wired apart
        lsr a
        lsr a
        ora #$F8
        ldy #3
        jsr row
        jmp scan
; sends those of Y keys in A, low when held, that have gone down since the last time
row:    eor #$FF
        pha
        eor OLD,x
        sta HELD
        pla
        sta OLD,x
        and HELD
        sta HELD
        inx
.key:   lsr HELD
        bcc .up
        lda NUMBER
        ora #$80
        sta $0C00
        and #$7F
        sta $0C00
.up:    inc NUMBER
        dey
        bne .key
        rts
        org $1FFA
        dw scan
        dw start
        dw scan
