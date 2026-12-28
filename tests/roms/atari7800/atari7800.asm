; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test cartridge for the Atari 7800, 16K. The picture: twenty rows of 32 letters in MARIA's mode 320A by way of
; its character lists, and under them our letters' own bytes as the other modes show them:
;   160A in its eight palettes, 160B; 320B and 320D; 320C; and two objects whose upper halves are in holes of the DMA
; An interrupt of the display list changes the mode and the background between them. The rows of the text:
;   0  the title
;   1  what the console's ROM left: B1, or 00 without one
;   2  the RAM's two parts, pages 0 and 1, and that these are pages of the second part
;   4  the loops between two blanks, with MARIA's DMA and without
;   5  the lines that the processor can wait for in a picture; the interrupts of one
;   6  the loops until the RIOT's timer has ended
;   7  the sounds
;   9  a figure for each input's bits that have changed since the start: SWCHA, SWCHB, the triggers, the four paddle pins
        cpu 6502
VARS    equ $E0
FRAMES  equ $F0
SPLIT   equ $F1
MARK    equ $F2
KEEP    equ $F3
COUNT   equ $F4
IRQS    equ $F6
IDLE    equ $80
SEEN    equ $90
LINES   equ 8

AUDC0   equ $15
AUDF0   equ $17
AUDV0   equ $19
INPT0   equ $08
BACK    equ $20
WSYNC   equ $24
MSTAT   equ $28
DPPH    equ $2C
DPPL    equ $30
CHBASE  equ $34
CTRL    equ $3C
SWCHA   equ $0280
CTLSWA  equ $0281
SWCHB   equ $0282
CTLSWB  equ $0283
INTIM   equ $0284
TIM64T  equ $0296

FONTRAM equ $1800
SCREEN  equ $2200
LISTS   equ $2500
ZONES   equ $2600
COPY    equ $2700
ROWS    equ 20

        org $C000
        ds $1000,$1B            ; dots of each colour, for the objects in the holes

start:  sei
        cld
        lda #$60
        sta CTRL                ; no DMA
        ldy $27F0
        ldx #$40                ; the pages that the processor needs: what isn't MARIA's and the TIA's
.fill:  txa
        eor #$55
        sta $00,x
        eor #$FF
        sta $0100,x
        inx
        bne .fill
        ldx #$40
        lda #0
        sta $2000               ; the errors, in the part that isn't tested yet
.check: txa
        eor #$55
        cmp $00,x
        bne .bad
        cmp $2000,x             ; the same cell
        bne .bad
        eor #$FF
        cmp $0100,x
        bne .bad
        cmp $2100,x
        beq .good
.bad:   inc $2000
.good:  inx
        bne .check
        ldx #$FF
        txs
        sty MARK
        lda $2000
        sta KEEP
        lda #0
        sta COPYTO+1
        lda #$18
        ldx #$20
        jsr region
        pha
        lda #$22
        ldx #$28
        jsr region
        pha
        jsr picture

        jsr say
        db 0,0,"VITRINE TEST ROM - 7800",0
        jsr say
        db 0,1,"CONSOLE ROM ",0
        lda MARK
        jsr hex
        jsr say
        db 0,2,"RAM ",0
        pla
        sta COUNT
        pla
        ora COUNT
        ora KEEP
        jsr verdict

        jsr say
        db 0,4,"LOOPS ",0
        jsr loops
        lda #$60
        sta CTRL
        jsr then
        db " AND ",0
        jsr loops
        lda #$43
        sta CTRL

        jsr say
        db 0,5,"LINES ",0
        jsr blank
        ldx #0
.line:  sta WSYNC
        inx
        bit MSTAT
        bpl .line
        txa
        jsr hex
        jsr then
        db " INTERRUPTS ",0
        jsr blank
        lda IRQS
        sta KEEP
        jsr blank
        lda IRQS
        sec
        sbc KEEP
        jsr hex

        jsr say
        db 0,6,"TIMER ",0
        lda #0
        sta COUNT+1
        tax
        lda #100
        sta TIM64T
.timer: inx
        bne .low
        inc COUNT+1
.low:   lda INTIM
        bne .timer
        stx COUNT
        jsr counted

        jsr say
        db 0,7,"SOUND ",0
        ldx #15
.sound: stx AUDC0
        stx AUDF0
        txa
        lsr a
        sta AUDC0+1
        stx AUDF0+1
        lda #8
        sta AUDV0
        sta AUDV0+1
        jsr blank
        jsr blank
        dex
        bne .sound
        stx AUDV0
        stx AUDV0+1
        jsr then
        db "DONE",0

        ldx #LINES-1
.first: jsr scan
        sta IDLE,x
        lda #0
        sta SEEN,x
        dex
        bpl .first
        lda COPYTO              ; the figures go to the same place of the copy each time
        sta KEEP
keys:   jsr blank
        lda KEEP
        sta COPYTO
        jsr say
        db 0,9,"KEYS ",0
        ldx #0
.next:  jsr scan
        eor IDLE,x
        ora SEEN,x
        sta SEEN,x
        jsr hex
        jsr then
        db " ",0
        inx
        cpx #LINES
        bne .next
.all:   lda wanted-1,x
        cmp SEEN-1,x
        bne keys
        dex
        bne .all
        jsr say
        db 0,10,"ALL KEYS SEEN",0
.stop:  jmp .stop
wanted: db $FF,$CB,$80,$80,$80,$80,$80,$80

; line X: the sticks, the switches, the triggers with one button a stick, and the paddles' pins with two
scan:   cpx #2
        bcs .pin
        cpx #1
        beq .switches
        lda SWCHA
        rts
.switches: lda #0
        sta CTLSWB
        lda SWCHB
        rts
.pin:   lda #$14
        sta CTLSWB
        lda #0
        cpx #4
        bcs .two
        lda #$14
.two:   sta SWCHB
        cpx #4
        bcs .paddle
        lda INPT0+4-2,x
        and #$80
        rts
.paddle: lda INPT0-4,x
        and #$80
        rts

counted: lda COUNT+1
        jsr hex
        lda COUNT
        jmp hex

; to the end of the next blank
blank:  bit MSTAT
        bmi blank
.wait:  bit MSTAT
        bpl .wait
.blank_over: bit MSTAT
        bmi .blank_over
        rts

; the loops while a picture is shown
loops:  jsr blank
        ldx #0
        stx COUNT+1
.loop:  inx
        bne .low
        inc COUNT+1
.low:   bit MSTAT
        bpl .loop
        stx COUNT
        jmp counted

; the letters turned so that MARIA finds a row of each in a page, the lists and the colours
picture: ldx #0
.clear: lda #32
        sta SCREEN,x
        sta SCREEN+$100,x
        sta SCREEN+$200,x
        lda #0
        sta COPY,x
        inx
        bne .clear
        lda #lo(font)
        sta PTR
        lda #hi(font)
        sta PTR+1
        ldx #font_first
.letter: ldy #0
        lda #hi(FONTRAM)+7
        sta COUNT+1
.row:   stx COUNT
        lda (PTR),y
        jsr poke
        iny
        dec COUNT+1
        cpy #8
        bne .row
        lda PTR
        clc
        adc #8
        sta PTR
        bcc .same
        inc PTR+1
.same:  inx
        cpx #font_first+font_count
        bne .letter
        lda #hi(FONTRAM)+7      ; every byte, after the letters
        sta COUNT+1
.page:  stx COUNT
        txa
        jsr poke
        inx
        bne .page
        ldx #font_first+font_count
        dec COUNT+1
        lda COUNT+1
        cmp #hi(FONTRAM)-1
        bne .page

        lda #lo(SCREEN)         ; the rows' lists
        sta PTR
        lda #hi(SCREEN)
        sta PTR+1
        ldx #0
.list:  lda PTR
        sta LISTS,x
        lda #$60                ; indirect, two colours of four
        sta LISTS+1,x
        lda PTR+1
        sta LISTS+2,x
        lda #0                  ; the first palette, 32 letters
        sta LISTS+3,x
        lda #16
        sta LISTS+4,x
        lda #0
        sta LISTS+5,x
        sta LISTS+6,x
        lda PTR
        clc
        adc #32
        sta PTR
        bcc .same2
        inc PTR+1
.same2: txa
        clc
        adc #7
        tax
        cpx #ROWS*7
        bne .list
        ldx #0
.zone:  lda zones,x
        sta ZONES,x
        inx
        cpx #zones_end-zones
        bne .zone

        ldx #31
.colour: txa
        and #3
        cmp #0
        beq .kept               ; MARIA's other registers are between the colours
        lda colours,x
        sta BACK,x
.kept:  dex
        bpl .colour
        lda #$02
        sta BACK
        lda #hi(FONTRAM)
        sta CHBASE
        lda #lo(ZONES)
        sta DPPL
        lda #hi(ZONES)
        sta DPPH
        lda #0
        sta FRAMES
        sta SPLIT
        sta COPYTO
        lda #hi(COPY)
        sta COPYTO+1
.shown: bit MSTAT
        bmi .shown
.wait:  bit MSTAT               ; the lists begin with a whole picture
        bpl .wait
        lda #$43
        sta CTRL
        rts
poke:   sty KEEPY
        ldy #0
        sta (COUNT),y
        ldy KEEPY
        rts

; the character A at ROW and COLUMN
glyph:  pha
        lda #0
        sta PTR+1
        lda ROW
        asl a
        asl a
        asl a
        asl a
        rol PTR+1
        asl a
        rol PTR+1
        adc COLUMN
        sta PTR
        lda PTR+1
        adc #hi(SCREEN)
        sta PTR+1
        ldy #0
        pla
        sta (PTR),y
        rts

; MARIA's interrupts: the first of a picture is the text's
nmi:    pha
        txa
        pha
        inc IRQS
        ldx SPLIT
        inc SPLIT
        lda modes,x
        sta WSYNC
        sta CTRL
        lda grounds,x
        sta BACK
        cpx #4
        bne .more
        lda #0
        sta SPLIT
        inc FRAMES
.more:  pla
        tax
        pla
irq:    rti
modes:  db $43,$40,$42,$43,$43
grounds: db $02,$90,$04,$C2,$02

zones:  db $0F                  ; sixteen empty lines, whose first sets the text's mode after the last picture's end
        dwbe none
        db $87
        dwbe LISTS
        db 7
        dwbe LISTS+7
        db 7
        dwbe LISTS+14
        db 7
        dwbe LISTS+21
        db 7
        dwbe LISTS+28
        db 7
        dwbe LISTS+35
        db 7
        dwbe LISTS+42
        db 7
        dwbe LISTS+49
        db 7
        dwbe LISTS+56
        db 7
        dwbe LISTS+63
        db 7
        dwbe LISTS+70
        db 7
        dwbe LISTS+77
        db 7
        dwbe LISTS+84
        db 7
        dwbe LISTS+91
        db 7
        dwbe LISTS+98
        db 7
        dwbe LISTS+105
        db 7
        dwbe LISTS+112
        db 7
        dwbe LISTS+119
        db 7
        dwbe LISTS+126
        db 7
        dwbe LISTS+133
        db $83
        dwbe none
        db 7
        dwbe coarse
        db 7
        dwbe wide
        db $83
        dwbe none
        db 7
        dwbe coarse
        db 7
        dwbe wide
        db $83
        dwbe none
        db 7
        dwbe wide
        db 7
        dwbe coarse
        db $83
        dwbe none
        db $27                  ; without the odd 2K of the upper half
        dwbe hole2
        db $47                  ; without the odd 4K
        dwbe hole4
        db $0F
        dwbe none
        db $0F
        dwbe none
        db $0F
        dwbe none
        db $0F
        dwbe none
        db $0F
        dwbe none
zones_end:

none:   db 0,0
; eight objects of four bytes, one of each palette, from the letters and what comes after them
coarse: db lo(FONTRAM+$41),$40,hi(FONTRAM),$1E+$20,252 ; comes in from the left; with two bits a cell from here on
        db lo(FONTRAM+$41),$1C+$00,hi(FONTRAM),8
        db lo(FONTRAM+$45),$1C+$20,hi(FONTRAM),24
        db lo(FONTRAM+$49),$1C+$40,hi(FONTRAM),40
        db lo(FONTRAM+$60),$1C+$60,hi(FONTRAM),56
        db lo(FONTRAM+$88),$1C+$80,hi(FONTRAM),72
        db lo(FONTRAM+$B0),$1C+$A0,hi(FONTRAM),88
        db lo(FONTRAM+$E4),$1C+$C0,hi(FONTRAM),104
        db lo(FONTRAM+$F8),$1C+$E0,hi(FONTRAM),120
        db 0,0
; two objects with four bits a cell, of both halves of the palettes
wide:   db lo(FONTRAM+$41),$C0,hi(FONTRAM),$00,8
        db lo(FONTRAM+$E0),$C0,hi(FONTRAM),$80,80
        db 0,0
hole2:  db $00,$40,$C4,$30,16   ; C400 to CBFF, of which C800 on is a hole
        db 0,0
hole4:  db $00,$40,$CC,$50,16   ; CC00 to D3FF
        db 0,0

colours: db $00,$34,$0F,$38, $00,$14,$18,$1C, $00,$44,$48,$4C, $00,$64,$68,$6C
        db $00,$84,$88,$8C, $00,$A4,$A8,$AC, $00,$C4,$C8,$CC, $00,$E4,$E8,$EC

        include "../common/say6502.asm"
        include "../common/font.asm"

        org $FFF8
        db $FF                  ; for every country
        db $43                  ; where a signed cartridge begins
        dw nmi
        dw start
        dw irq
