; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Visual 1050's display processor, a 6502 with 8K at E000. It tests its memory, sets up the 6845,
; tells the Z80 what it found, and then draws what the Z80 sends: a character, 10 for the next line, 2 for plain, 3 for bold,
; 4 for blinking, and 5 to be called back by an interrupt.
        cpu 6502
CRTC    equ $8000               ; and its registers
PORTA   equ $9000               ; what came from the Z80
PORTB   equ $9001               ; what goes to it
STATUS  equ $9002
CONTROL equ $9003
LOOK    equ $A000
CALL    equ $B000
SEEN    equ $C000               ; ends the picture's interrupt
; the zero page
PTR     equ $00
DOTS    equ $02
FAULT   equ $04
SHADE   equ $05
BLINK   equ $06
COLUMN  equ $07
ROW     equ $08
LINE    equ $09
TICKS   equ $0A
AT      equ $0B                 ; the line's first byte, and the letter's
LETTER  equ $0D
RASTERS equ $0F                 ; left in this row of the 6845's

        org $E000
start:  sei
        cld
        ldx #$FF
        txs
        lda #$A7                ; port A takes and port B gives, both by strobes
        sta CONTROL

; ---- the memory, which is the picture's too ----
        lda #0
        sta FAULT
        sta PTR
        lda #2
        sta PTR+1
        ldy #0
fill:   tya
        eor PTR+1
        eor #$55
        sta (PTR),y
        iny
        bne fill
        inc PTR+1
        bpl fill
        lda #2
        sta PTR+1
check:  tya
        eor PTR+1
        eor #$55
        cmp (PTR),y
        beq good
        inc FAULT
good:   lda #0
        sta (PTR),y
        iny
        bne check
        inc PTR+1
        bpl check
        ldx #0
        stx FAULT+1
        lda FAULT
        beq crtset
        lda #1
        sta FAULT

; ---- the 6845: 100 characters by 320 lines, of which 80 by 100 rows of three show ----
crtset: stx CRTC
        lda crt,x
        sta CRTC+1
        inx
        cpx #16
        bne crtset
        lda #0
        sta SHADE
        sta COLUMN
        sta ROW
        sta TICKS
        lda #$C0
        sta BLINK
        sta LOOK
        lda FAULT
        jsr send
        cli

main:   jsr take
        cmp #32
        bcs draw
        cmp #10
        beq newline
        cmp #5
        beq callback
        sbc #1                  ; the carry is clear: 2 to 4 give 0 to 2
        sta SHADE
        jmp main
callback:
        lda #$5A
        jsr send
        sta CALL
        jmp main
newline:
        lda #0
        sta COLUMN
        inc ROW
        jmp main

; A character: eight lines, three of them in each row of the 6845's, each line of a row in a memory of its own
draw:   sec
        sbc #32
        ldx #0
        stx LETTER+1
        asl a
        asl a
        rol LETTER+1
        asl a
        rol LETTER+1
        clc
        adc #font&255
        sta LETTER
        lda LETTER+1
        adc #font/256
        sta LETTER+1
        ldx ROW                 ; 320 bytes for each row of text
        lda rowlow,x
        clc
        adc COLUMN
        sta AT
        lda rowhigh,x
        adc #$20
        sta AT+1
        lda #0
        sta LINE
        lda #3
        sta RASTERS
glyph:  ldy LINE
        lda (LETTER),y
        ldx #0
        pha
        lda BLINK
        ora #4                  ; the attributes go in with the byte
        ora SHADE
        sei
        sta LOOK
        pla
        sta (AT,x)              ; (AT),y would read the byte first, and with it its old attributes
        cli
        lda BLINK
        sta LOOK
        inc LINE
        lda LINE
        cmp #8
        beq drawn
        dec RASTERS
        beq below
        lda AT+1
        clc
        adc #$20
        sta AT+1
        jmp glyph
below:  lda #3
        sta RASTERS
        lda AT
        clc
        adc #80
        sta AT
        lda AT+1
        adc #0
        sec
        sbc #$40
        sta AT+1
        jmp glyph
drawn:  inc COLUMN
        lda COLUMN
        cmp #72
        bne same
        lda #0
        sta COLUMN
        inc ROW
same:   jmp main

take:   lda STATUS
        and #$20
        beq take
        lda PORTA
        ldx #$0F                ; taken: PC7 high, and low
        stx CONTROL
        dex
        stx CONTROL
        rts
send:   sta PORTB
        ldx #$0D                ; PC6
        stx CONTROL
        dex
        stx CONTROL
        rts

; Each picture's end
irq:    pha
        sta SEEN
        inc TICKS
        lda TICKS
        and #$1F
        bne nothing
        lda BLINK
        eor #$80
        sta BLINK
        sta LOOK
nothing:
        pla
        rti

crt:    db 99,80,84,$0A, 105,2,100,102, 0,2,$20,0, 0,0,0,0
rowlow: db 0,$40,$80,$C0, 0,$40,$80,$C0, 0,$40,$80,$C0, 0,$40,$80,$C0, 0,$40,$80,$C0, 0,$40,$80,$C0, 0
rowhigh: db 0,1,2,3, 5,6,7,8, 10,11,12,13, 15,16,17,18, 20,21,22,23, 25,26,27,28, 30
font:
        font 8
        ds $FFFA-$,$FF
        dw start,start,irq
