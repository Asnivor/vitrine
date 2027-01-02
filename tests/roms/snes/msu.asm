; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test cartridge for the MSU-1: 32K in the lower map. msu.py puts it together with the chip's files. It says:
;   NAME        the chip's six letters
;   DATA        bytes 0 to 3 of its data, and the two from 102h on
;   NONE        what the chip says of a track that isn't there
;   PLAYS       the same of the track that plays from then on, a tone that goes round for ever
; The sound unit has nothing to do but to be switched on.
        cpu 65816
PLACE   equ $18                 ; in the picture's memory, where text goes
LOGAT   equ $1A
LOG     equ $1000               ; what is said, for the tests
TEXTMAP equ $5800
SOUNDAT equ $0500

        org $8000
start:  sei
        clc
        xce
        rep #$38
        ldx #$1FFF
        txs
        lda #$0000
        tcd
        sep #$20
        phk
        plb
        lda #$80
        sta $2100
        stz $4200
        stz $420B
        stz $420C
        ldx #$2101
.quiet: stz $0000,x
        stz $0000,x
        inx
        cpx #$2134
        bne .quiet

        lda #$80
        sta $2115
        ldx #$4100
        stx $2116
        ldx #$0000
.font:  lda letters,x
        sta $2118
        stz $2119
        inx
        cpx #$0200
        bne .font
        ldx #TEXTMAP
        stx $2116
        ldy #$0020
        ldx #$0400
.space: sty $2118
        dex
        bne .space
        lda #$58                ; mode 0: the first layer's map, its letters, and white ones
        sta $2107
        lda #$04
        sta $210B
        lda #$01
        sta $212C
        sta $2121
        lda #$FF
        sta $2122
        lda #$7F
        sta $2122
        ldx #TEXTMAP+$42
        stx PLACE
        ldx #LOG
        stx LOGAT

; the sound unit: its own program takes ours
        ldx #$BBAA
.ready: cpx $2140
        bne .ready
        ldx #SOUNDAT
        stx $2142
        lda #$01
        sta $2141
        lda #$CC
        sta $2140
.begun: cmp $2140
        bne .begun
        ldx #$0000
.send:  lda sound,x
        sta $2141
        txa
        sta $2140
.taken: cmp $2140
        bne .taken
        inx
        cpx #sound_end-sound
        bne .send
        ldx #SOUNDAT
        stx $2142
        stz $2141
        lda #lo(sound_end-sound+1)
        sta $2140

        ldx #t_name
        jsr print
        ldx #$0000
.name:  lda $2002,x
        phx
        jsr letter
        plx
        inx
        cpx #$0006
        bne .name

        ldx #t_data
        jsr print
        ldx #$0000
        stx $2000
        stx $2002
        jsr byte
        jsr byte
        jsr byte
        jsr byte
        ldx #$0102
        stx $2000
        ldx #$0000
        stx $2002
        jsr byte
        jsr byte

        ldx #t_none
        jsr print
        ldx #$0007
        stx $2004
        lda $2000
        jsr hex
        ldx #t_plays
        jsr print
        ldx #$0001
        stx $2004
        lda #$C0
        sta $2006
        lda #$03
        sta $2007
        lda $2000
        jsr hex
        lda #$0F
        sta $2100
.forever: bra .forever

byte:   lda $2001
        jsr hex
        lda #' '
        bra letter
print:  lda $0000,x
        beq .done
        inx
        cmp #10
        beq .line
        jsr letter
        bra print
.line:  rep #$20
        lda PLACE
        and #$FFE0
        clc
        adc #$0042
        sta PLACE
        sep #$20
        bra print
.done:  rts
hex:    pha
        lsr a
        lsr a
        lsr a
        lsr a
        jsr digit
        pla
digit:  and #$0F
        cmp #10
        bcc .low
        adc #6
.low:   adc #'0'
letter: ldy LOGAT
        sta $0000,y
        iny
        sty LOGAT
        ldy PLACE
        sty $2116
        sta $2118
        stz $2119
        iny
        sty PLACE
none:   rts
still:  rti

t_name: db "VITRINE MSU-1 TEST",10,10,"NAME    ",0
t_data: db 10,"DATA    ",0
t_none: db 10,"NONE    ",0
t_plays: db 10,"PLAYS   ",0

letters: font 8

sound:
        cpu spc700
        clrp
        mov $F2,#$6C            ; switched on, no echo
        mov $F3,#$20
rest:   bra rest
sound_end:

        cpu 65816
        org $FFB0
        db "VI","VITR",0,0,0,0,0,0,0,0,0,0
        db "VITRINE MSU-1 TEST   "
        db $30,$00,$05,$00,$01,$33,$00
        dw $FFFF,$0000
        dw 0,0,none,none,none,still,none,still
        dw 0,0,none,none,none,none,start,none
