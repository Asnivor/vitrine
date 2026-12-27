; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own cartridge for the Atari 2600, 4K. The picture, from the top:
;   128 lines  every colour once, under a playfield that counts, mirrored; its lower half in the players' colours
;    32 lines  both players, both missiles and the ball in all the sizes and copies, moved a dot a line
;    16 lines  the ports: the sticks on the left half, the console's switches on the right
; What it finds out is in RAM, at TEXT: the memory, the loops counted in 1280 cycles of the timer, whether a player on
; the playfield was seen as a hit, every line of the ports that has been low since the start, and the lines that the
; paddles of the left port took to charge.
; The first voice plays every AUDC, the second goes up the scale of AUDF.
        cpu 6502
VSYNC   equ $00
VBLANK  equ $01
WSYNC   equ $02
NUSIZ0  equ $04
NUSIZ1  equ $05
COLUP0  equ $06
COLUP1  equ $07
COLUPF  equ $08
COLUBK  equ $09
CTRLPF  equ $0A
PF0     equ $0D
PF1     equ $0E
PF2     equ $0F
RESP0   equ $10
RESP1   equ $11
RESM0   equ $12
RESM1   equ $13
RESBL   equ $14
AUDC0   equ $15
AUDC1   equ $16
AUDF0   equ $17
AUDF1   equ $18
AUDV0   equ $19
AUDV1   equ $1A
GRP0    equ $1B
GRP1    equ $1C
ENAM0   equ $1D
ENAM1   equ $1E
ENABL   equ $1F
HMP0    equ $20
HMP1    equ $21
HMM0    equ $22
HMM1    equ $23
HMBL    equ $24
HMOVE   equ $2A
CXCLR   equ $2C
CXP0FB  equ $32
INPT0   equ $38
INPT1   equ $39
INPT4   equ $3C
INPT5   equ $3D
SWCHA   equ $0280
SWCHB   equ $0282
INTIM   equ $0284
TIM64T  equ $0296

COUNT   equ $80                 ; frames
SEEN    equ $81                 ; SWCHA, SWCHB, INPT4 and INPT5: a 0 for each line that has been low
POT0    equ $85
POT1    equ $86
WORK    equ $87
TEXT    equ $90

        org $F000
start:  sei
        cld
; the memory, before anything is kept in it
        ldx #$80
.fill:  txa
        sta $00,x
        inx
        bne .fill
        ldx #$80
.check: txa
        cmp $00,x
        bne fault
        eor #$FF
        sta $00,x
        inx
        bne .check
        ldx #$80
.again: txa
        eor #$FF
        cmp $00,x
        bne fault
        inx
        bne .again
        ldy #0
        beq clear
fault:  ldy #1

clear:  ldx #0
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
        cpy #0
        beq .sound
        lda #'X'
        sta TEXT+4
.sound: lda #$FF
        ldx #3
.seen:  sta SEEN,x
        dex
        bpl .seen

; the timer: 20 of its counts, in loops of nine cycles
        lda #20
        sta TIM64T
        ldx #0
.wait:  inx
        lda INTIM
        bne .wait
        txa
        ldx #T_TIMER-WORDS
        jsr hex

frame:  lda #2
        sta WSYNC
        sta VSYNC
        sta WSYNC
        sta WSYNC
        sta WSYNC
        lda #0
        sta VSYNC
        lda #42
        sta TIM64T
        inc COUNT
        jsr look
        jsr play
        lda #$1C
        sta COLUP0
        lda #$8A
        sta COLUP1
        lda #$0E
        sta COLUPF
        lda #1
        sta CTRLPF
        lda #$A0
        sta PF0
        ldx #0
        stx POT0
        stx POT1
        stx GRP0
        stx GRP1
        stx ENAM0
        stx ENAM1
        stx ENABL
.top:   lda INTIM
        bne .top
        sta WSYNC
        sta VBLANK              ; the picture begins, and the paddles charge

; ---- the colours ----
.line:  sta WSYNC
        txa
        asl a
        sta COLUBK
        txa
        sta PF1
        eor #$FF
        sta PF2
        bit INPT0
        bmi .full0
        stx POT0
.full0: bit INPT1
        bmi .full1
        stx POT1
.full1: cpx #64
        bne .same
        lda #3
        sta CTRLPF
.same:  inx
        bpl .line

; ---- the objects ----
        sta WSYNC
        lda #0
        sta COLUBK
        sta PF0
        sta PF1
        lda #$18
        sta PF2                 ; a strip for them to cross
        lda #$10
        sta HMP0
        lda #$F0
        sta HMP1
        sta WSYNC
        sta CXCLR
        ldx #5
.over:  dex
        bne .over
        sta RESP0
        nop
        sta RESM0
        nop
        nop
        sta RESP1
        nop
        sta RESM1
        nop
        sta RESBL
        lda #$20
        sta HMM0
        lda #$E0
        sta HMM1
        lda #$70
        sta HMBL
        lda #2
        sta ENAM0
        sta ENAM1
        sta ENABL
        ldx #31
.object: sta WSYNC
        sta HMOVE
        txa
        lsr a
        lsr a
        sta NUSIZ0
        asl a
        asl a
        asl a
        asl a
        sta NUSIZ1
        sta CTRLPF
        txa
        and #7
        tay
        lda SHAPE,y
        sta GRP0
        eor #$FF
        sta GRP1
        dex
        bpl .object

; ---- the ports ----
        sta WSYNC
        lda #0
        sta GRP0
        sta GRP1
        sta ENAM0
        sta ENAM1
        sta ENABL
        sta NUSIZ0
        sta CTRLPF
        sta PF2
        lda #$44
        sta COLUBK
        ldx #15
.ports: sta WSYNC
        lda SWCHA
        sta PF1
        lda #$FF
        sta GRP0
        nop
        nop
        nop
        nop
        nop
        nop
        nop
        nop
        lda SWCHB
        sta PF1
        dex
        bne .ports

        sta WSYNC
        lda #$82
        sta VBLANK
        lda #0
        sta PF1
        sta GRP0
        lda #51
        sta TIM64T
        lda CXP0FB
        rol a
        lda #0
        adc #'0'
        sta TEXT+T_HIT-WORDS
        jsr tell
.end:   lda INTIM
        bne .end
        jmp frame

; ---- the inputs ----
look:   lda SWCHA
        and SEEN
        sta SEEN
        lda SWCHB
        and SEEN+1
        sta SEEN+1
        lda INPT4
        ora #$7F
        and SEEN+2
        sta SEEN+2
        lda INPT5
        ora #$7F
        and SEEN+3
        sta SEEN+3
        rts

tell:   lda SEEN
        ldx #T_STICKS-WORDS
        jsr hex
        lda SEEN+1
        ldx #T_SWITCHES-WORDS
        jsr hex
        lda SEEN+2
        ldx #T_FIRE-WORDS
        jsr hex
        lda SEEN+3
        ldx #T_FIRE-WORDS+2
        jsr hex
        lda POT0
        ldx #T_PADDLES-WORDS
        jsr hex
        lda POT1
        ldx #T_PADDLES-WORDS+2
hex:    sta WORK
        lsr a
        lsr a
        lsr a
        lsr a
        jsr .digit
        lda WORK
        and #15
.digit: cmp #10
        bcc .number
        adc #6
.number: adc #'0'
        sta TEXT,x
        inx
        rts

; ---- the sound ----
play:   lda COUNT
        lsr a
        lsr a
        lsr a
        sta AUDC0
        and #15
        eor #$1F
        sta AUDF1
        lda #4
        sta AUDC1
        lda COUNT
        and #31
        sta AUDF0
        lda #10
        sta AUDV0
        lda #5
        sta AUDV1
        rts

SHAPE:  db $FF,$81,$BD,$A5,$A5,$BD,$81,$FF
WORDS:  db "RAM OK TIMER "
T_TIMER: db "00 HIT "
T_HIT:  db "0 PORTS "
T_STICKS: db "FF"
T_SWITCHES: db "FF"
T_FIRE: db "FFFF PADDLES "
T_PADDLES: db "0000"
WORDS_END:

        org $FFFC
        dw start,start
