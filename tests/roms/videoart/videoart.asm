; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; What stands in for the ROM of the Video Art's processor. It writes with the EF9367, a dot at a time, 16 letters a row; the
; last row that it wrote is also in the RAM, at $40, for the test to read. The rows:
;   0, 1  the title, and the RAM
;   2  the first and the last byte of a cartridge of 16K
;   3  the loops in a picture, by the EF9367's interrupt
;   4  the loops until the processor's timer has interrupted
;   5  a dot's colour as LJN's chip reads it back: 9
;   6  the converter: the stick across and up, the slider
;   7  the buttons that have been pressed, a bit each
; Under them are blocks of the sixteen colours, a fan of lines that turn them over, and dotted ones.
        cpu 6805
PORTA   equ $00
PORTB   equ $01
PORTC   equ $02
PORTD   equ $03
DDRA    equ $04
DDRB    equ $05
DDRC    equ $06
TDR     equ $08
TCR     equ $09
ACR     equ $0E
ARR     equ $0F
TEXT    equ $40                 ; 16 letters
T       equ $50
COL     equ $51
ROW     equ $52
LINE    equ $53
DOTS    equ $54
FROM    equ $55
HITS    equ $56
COUNT   equ $57                 ; two bytes
SEEN    equ $59
LETTER  equ $5A
SHOW    equ $5B
PAIRS   equ $5C
PAIR    equ $5D
BITS    equ $5E

        org 0                   ; the file begins where the processor's addresses do
        db 0
        org $100
        include "../common/font.asm"

start:  rsp
        lda #$FF
        sta PORTA
        sta PORTB
        sta PORTC
        sta DDRA
        sta DDRB
        sta DDRC
        clr PORTA               ; the errors, while there is no RAM to trust
        ldx #$40
.fill:  txa
        eor #$55
        sta ,x
        incx
        cpx #$80
        bne .fill
        ldx #$40
.check: txa
        eor #$55
        cmp ,x
        bne .bad
        coma
        sta ,x
        cmp ,x
        beq .good
.bad:   inc PORTA
.good:  incx
        cpx #$80
        bne .check
        ldx #$5F
.clear: clr ,x
        decx
        cpx #$3F
        bne .clear
        lda PORTA
        sta HITS

        lda #0                  ; no interrupts, the pen up
        ldx #1
        jsr write
        jsr ready
        lda #1                  ; blue
        jsr colour
        lda #4                  ; everywhere
        jsr command
        lda #1                  ; its eraser from here on, which puts a colour down
        ldx #1
        jsr write
        lda #3
        jsr colour

        lda #0
        ldx #title-messages
        jsr say
        lda #1
        ldx #ram-messages
        jsr say
        ldx #good-messages
        tst HITS
        beq .fine
        ldx #fault-messages
        jsr then
.broken: bra .broken
.fine:  jsr then

        lda #2
        ldx #cart-messages
        jsr say
        lda #0
        ldx #0
        jsr cartridge
        jsr hex
        lda #$3F
        ldx #$FF
        jsr cartridge
        jsr hex

        lda #3
        ldx #loops-messages
        jsr say
        jsr picture
        lda COUNT
        jsr hex
        lda COUNT+1
        jsr hex

        lda #4
        ldx #timer-messages
        jsr say
        clr COUNT
        clr HITS
        lda #5
        sta TDR
        lda #$08                ; its mask off, its prescaler begun anew
        sta TCR
        cli
.timer: inc COUNT
        tst HITS
        beq .timer
        sei
        lda COUNT
        jsr hex

        jsr blocks
        lda #5
        ldx #dot-messages
        jsr say
        jsr ready
        lda #$9D                ; the chip lets the processor read
        jsr chip
        ldx #9                  ; the tenth block's second dot
        lda #4*(9*8+1)-256
        jsr write
        ldx #8
        lda #1
        jsr write
        lda #0
        ldx #10
        jsr write
        lda #100
        ldx #11
        jsr write
        lda #$0F
        jsr command
        jsr ready
        lda #1                  ; what the chip takes meanwhile: that it may go on
        sta PORTA
        clr DDRA
        bclr 2,PORTB            ; the lower two bits are given while its command's place is 0 or 4
        lda PORTA
        and #3
        sta T
        bset 2,PORTB
        bclr 2,PORTB
        lda PORTA
        bset 2,PORTB
        and #3
        lsla
        lsla
        ora T
        ldx #$FF
        stx DDRA
        sta HITS
        lda #3
        jsr colour
        lda HITS
        jsr hex

        jsr lines
        clr SEEN
keys:   lda #6
        ldx #stick-messages
        jsr say
        lda #1
        jsr convert
        jsr hex
        lda #2
        jsr convert
        jsr hex
        lda #0
        jsr convert
        jsr hex
        lda #7
        ldx #keys_text-messages
        jsr say
        bclr 5,PORTB
        lda PORTD
        bset 5,PORTB
        jsr pair
        bclr 6,PORTB
        lda PORTD
        bset 6,PORTB
        jsr pair
        bclr 7,PORTB
        lda PORTD
        bset 7,PORTB
        jsr pair
        lda SEEN
        jsr hex
        lda SEEN
        cmp #$3F
        bne keys
        ldx #all-messages
        jsr then
.stop:  bra .stop

; the two buttons of a line, into SEEN
pair:   coma
        and #$C0
        ora PAIRS
        sta PAIRS
        lda PAIRS
        ldx PAIR
        cpx #2
        beq .last
        lsra
        lsra
        sta PAIRS
        inc PAIR
        rts
.last:  lsra
        lsra
        ora SEEN
        sta SEEN
        clr PAIRS
        clr PAIR
        rts

; channel A
convert: sta ACR
.wait:  brclr 7,ACR,.wait
        lda ARR
        rts

; A to the register X of the EF9367
write:  sta PORTA
        stx PORTC
        bclr 0,PORTB
        bset 0,PORTB
        rts
; the register X
read:   clr DDRA
        txa
        ora #$10
        sta PORTC
        bclr 0,PORTB
        lda PORTA
        bset 0,PORTB
        ldx #$FF
        stx DDRA
        rts
; A as a command, when the last is done
command: sta T
        jsr ready
        lda T
        clrx
        bra write
ready:  ldx #0
        bsr read
        bit #4
        beq ready
        rts
; the colour A for what is drawn
colour: lsla
        lsla
        lsla
        lsla
        ora #$08
; A to LJN's chip
chip:   sta T
        sta PORTA
        bclr 1,PORTB
        bclr 2,PORTB
        bset 2,PORTB
        bset 1,PORTB
        bsr .two
        bsr .two
.two:   lsr T
        lsr T
        lda T
        sta PORTA
        bclr 2,PORTB
        bset 2,PORTB
        rts
; the byte X of the page A
cartridge: sta PORTC
        clr DDRA
        bclr 1,PORTB
        bset 1,PORTB
        stx PORTC
        bclr 4,PORTB
        lda PORTA
        bset 4,PORTB
        ldx #$FF
        stx DDRA
        rts

; the loops from one interrupt of the EF9367 to the next
picture: lda #$21               ; at each blank
        ldx #1
        jsr write
        clr COUNT
        clr COUNT+1
        clr HITS
        cli
.first: tst HITS
        beq .first
.loop:  inc COUNT+1
        bne .low
        inc COUNT
.low:   lda HITS
        cmp #2
        bne .loop
        sei
        lda #1
        ldx #1
        jmp write
irq:    inc HITS
        ldx #0                  ; its reading lets the pin go
        jsr read
        rti
timer_irq: inc HITS
        lda #$40
        sta TCR
        rti

; the message X on the row A
say:    sta ROW
        clr COL
        stx FROM
        ldx #15
        lda #32
.blank: sta TEXT,x
        decx
        bpl .blank
        ldx FROM
then:   stx FROM
.next:  ldx FROM
        lda messages,x
        beq .end
        jsr putc
        inc FROM
        bra .next
.end:   rts
hex:    sta SHOW
        lsra
        lsra
        lsra
        lsra
        bsr digit
        lda SHOW
        and #15
digit:  add #'0'
        cmp #'9'+1
        bcs putc
        add #7
; the letter A: only its dots are drawn, and before them the colour under it
putc:   ldx COL
        sta TEXT,x
        sta LETTER
        lda #1
        jsr colour
        ldx #8                  ; a block of eight by eight dots under it
        lda COL                 ; its left: 32 of the finer dots each
        lsra
        lsra
        lsra
        jsr write
        ldx #9
        lda COL
        lsla
        lsla
        lsla
        lsla
        lsla
        jsr write
        jsr height
        sub #7
        jsr write
        lda #$82                ; the block has four by four
        ldx #3
        jsr write
        lda #$0B
        jsr command
        lda #3
        jsr colour
        jsr ready
        jsr height
        sta DOTS
        clr LINE
.line:  ldx #11
        lda DOTS
        jsr write
        dec DOTS
        lda LETTER
        sub #32
        lsla
        lsla
        lsla                    ; and the carry is for the second half of the letters
        bcs .second
        add LINE
        tax
        lda font,x
        bra .got
.second: add LINE
        tax
        lda font+256,x
.got:   sta BITS
        ldx #8                  ; drawing the eighth letter's end has carried into it
        lda COL
        lsra
        lsra
        lsra
        jsr write
        ldx #9
        lda COL
        lsla
        lsla
        lsla
        lsla
        lsla
        jsr write
.dot:   tst BITS
        beq .done
        bpl .clear
        lda #$E0                ; four dots across
        jsr command
        bra .on
.clear: ldx #9
        jsr read
        add #3
        ldx #9
        jsr write
.on:    jsr ready
        ldx #9
        jsr read
        add #1
        ldx #9
        jsr write
        lsl BITS
        bra .dot
.done:  inc LINE
        lda LINE
        cmp #8
        bne .line
        inc COL
        rts
; the top of the row in the EF9367's lines, which count from below; X is its register
height: lda #200
        ldx ROW
.up:    beq .there
        sub #9
        decx
        bra .up
.there: ldx #11
        rts

; the sixteen colours
blocks: lda #$84
        ldx #3
        jsr write
        clr COL
.next:  lda COL
        jsr colour
        ldx #8
        lda COL
        lsra
        lsra
        lsra
        jsr write
        ldx #9
        lda COL
        lsla
        lsla
        lsla
        lsla
        lsla
        jsr write
        lda #96
        ldx #11
        jsr write
        lda #$0B
        jsr command
        inc COL
        lda COL
        cmp #16
        bne .next
        rts

; a fan from the corner with the pen, which turns the dots over (four of the finer ones beside each other: not at all), and one with each kind of line
lines:  lda #3
        ldx #1
        jsr write
        lda #0
        sta LINE
.fan:   jsr corner
        lda LINE
        ldx #5
        jsr write
        lda #88
        ldx #7
        jsr write
        lda #$11
        jsr command
        lda LINE
        add #12
        sta LINE
        cmp #96
        bne .fan
        lda #1
        ldx #1
        jsr write
        clr LINE
.kind:  lda LINE
        ldx #2
        jsr write
        jsr corner
        lda LINE
        lsla
        lsla
        add #4
        ldx #11
        jsr write
        ldx #8
        lda #1
        jsr write
        lda #$FF
        ldx #5
        jsr write
        lda #$10
        jsr command
        inc LINE
        lda LINE
        cmp #4
        bne .kind
        lda #0
        ldx #2
        jmp write
corner: jsr ready
        lda #5
        jmp command

messages:
title:  db "VIDEO ART TEST",0
ram:    db "RAM ",0
good:   db "GOOD",0
fault:  db "FAULT",0
cart:   db "CART ",0
loops:  db "LOOPS ",0
timer:  db "TIMER ",0
dot:    db "DOT ",0
stick:  db "STICK ",0
keys_text: db "KEYS ",0
all:    db " ALL",0

        org $FF8
        dwbe timer_irq
        dwbe irq
        dwbe start
        dwbe start
