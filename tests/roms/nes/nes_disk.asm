; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM in the place of the Famicom Disk System's, 8K at E000h. It wants the disk of nes_card.asm. The
; text's rows:
;   1  the title
;   3  the adapter's RAM, pages 60h to DFh
;   4  its timer: whether an interrupt's flag comes, and the loops until then
;   6  the disk's first block: its mark and the three letters of the game
;   7  the file on it
;   8  the number of the file that this ROM writes behind that one, as it reads it back
;  10  the other side's number, after the disk has been turned
;  12  the voice has been heard
; GOOD behind a block is its check sum's.
        cpu 6502
VARS    equ $10
COUNT   equ $22
WHERE   equ $24
MOTOR   equ $26
SUM     equ $27
BUFFER  equ $0300
COPY    equ $0600

PPUCTRL equ $2000
PPUMASK equ $2001
PPUSTAT equ $2002
SCROLL  equ $2005
PPUADDR equ $2006
PPUDATA equ $2007
STATUS  equ $4030
CONTROL equ $4025

        org $E000
start:  sei
        cld
        ldx #$40
        stx $4017
        ldx #$FF
        txs
        inx
        stx PPUCTRL
        stx PPUMASK
        stx $4010
        stx $4022
        bit PPUSTAT
.first: bit PPUSTAT
        bpl .first
        txa
.clear: sta $00,x
        sta COPY,x
        inx
        bne .clear
.second: bit PPUSTAT
        bpl .second
        lda #hi(COPY)
        sta COPYTO+1
        lda #0
        sta $4023
        lda #3
        sta $4023               ; the disk's and the voice's registers on
        lda #$26
        sta CONTROL
        jsr screen
        jsr say
        db 2,1,"VITRINE TEST ROM - DISK SYSTEM",0
        jsr say
        db 2,3,"RAM ",0
        lda #$60
        ldx #$E0
        jsr region
        jsr verdict

        lda #lo(20000)
        sta $4020
        lda #hi(20000)
        sta $4021
        lda STATUS
        lda #2
        sta $4022
        ldx #0
        ldy #0
.timer: inx
        bne .low
        iny
        beq .late
.low:   lda STATUS
        lsr a
        bcc .timer
.late:  stx COUNT
        sty COUNT+1
        jsr say
        db 2,4,"TIMER ",0
        lda COUNT+1
        jsr hex
        lda COUNT
        jsr hex

; the disk
        jsr say
        db 2,6,"DISK ",0
        jsr show
        jsr begin
        jsr first
        jsr hide
        ldx #0
.mark:  lda BUFFER+1,x
        jsr putc
        inx
        cpx #14
        bne .mark
        lda #' '
        jsr putc
        ldx #0
.game:  lda BUFFER+16,x
        jsr putc
        inx
        cpx #3
        bne .game
        lda #' '
        jsr putc
        lda SUM
        jsr verdict

        jsr again               ; it has gone on meanwhile
        ldx #2
        jsr gapped
        ldx #16
        jsr gapped
        ldx BUFFER+13           ; the file's size, and the block's kind
        inx
        jsr gapped
; a file behind it: a gap, the mark for its end, 16 bytes and their sum
        lda #$29
        sta CONTROL
        ldy #11
        jsr wait
        lda #$80
        sta $4024
        lda #$69
        sta CONTROL
        ldx #0
.out:   jsr byte
        lda written,x
        sta $4024
        inx
        cpx #16
        bne .out
        jsr byte                ; the last one goes on its way
        lda #$79
        sta CONTROL
        jsr byte
        jsr byte
        jsr byte
        lda #$2D
        sta CONTROL

        jsr again
        ldx #2
        jsr gapped
        ldx #16
        jsr gapped
        ldx BUFFER+13
        inx
        jsr gapped
        jsr hide
        jsr say
        db 2,7,"FILE ",0
        ldx #1
.text:  lda BUFFER,x
        jsr putc
        inx
        cpx #21
        bne .text
        lda #' '
        jsr putc
        lda SUM
        jsr verdict
        jsr again
        ldx #2
        jsr gapped
        ldx #16
        jsr gapped
        ldx BUFFER+13
        inx
        jsr gapped
        ldx #16
        jsr gapped
        jsr hide
        jsr say
        db 2,8,"WRITTEN ",0
        lda BUFFER+1
        jsr hex
        lda #' '
        jsr putc
        lda SUM
        jsr verdict

        lda #$26
        sta CONTROL
        jsr say
        db 2,10,"TURN IT ",0
        jsr show
.in:    lda $4032
        lsr a
        bcc .in
        jsr begin
        jsr first
        jsr hide
        lda BUFFER+21
        jsr hex
        lda #' '
        jsr putc
        lda SUM
        jsr verdict

; the voice: a saw, first with its loudness falling and then with its pitch bent
        lda #$26
        sta CONTROL
        lda #$80
        sta $4089
        ldx #0
.wave:  txa
        sta $4040,x
        inx
        cpx #64
        bne .wave
        lda #0
        sta $4089
        lda #$80
        sta $4087
        ldx #0
.table: lda bends,x
        sta $4088
        inx
        cpx #32
        bne .table
        lda #$20
        sta $408A
        lda #$A0
        sta $4080
        lda #$0A
        sta $4080
        lda #0
        sta $4085
        lda #$80
        sta $4084
        lda #$20
        sta $4082
        lda #4
        sta $4083
        ldy #200
        jsr wait
        lda #$A0
        sta $4080
        lda #$90
        sta $4084
        lda #$40
        sta $4086
        lda #0
        sta $4087
        ldy #200
        jsr wait
        lda #$80
        sta $4083
        jsr say
        db 2,12,"VOICE DONE",0
        jsr show
stop:   jmp stop

; the motor on, and the first gap over
begin:  lda $4032
        lsr a
        bcs begin
        lda #$2F
        sta CONTROL
        lda #$2D
        sta CONTROL
.ready: lda $4032
        and #2
        bne .ready
        ldy #180
        jmp wait
; round to the start, and the first block
again:  lda #$26
        sta CONTROL
        ldy #255
        jsr wait
        ldy #255
        jsr wait
        jsr begin
first:  ldx #56
        jmp block
; the next block, after a part of the gap
gapped: txa
        pha
        ldy #5
        jsr wait
        pla
        tax
; X bytes to BUFFER, and SUM is 0 if the check sum is right
block:  lda #$6D
        sta CONTROL
        stx COUNT
        ldx #0
.next:  jsr byte
        lda $4031
        sta BUFFER,x
        inx
        cpx COUNT
        bne .next
        lda #$7D
        sta CONTROL
        jsr byte
        lda $4031
        jsr byte2
        and #$10
        sta SUM
        lda $4031
        lda #$2D
        sta CONTROL
        rts
; until a byte has gone or come
byte:
byte2:  lda STATUS
        sta KEEPX
        and #2
        beq byte
        lda KEEPX
        rts
; Y thousandths of a second
wait:   ldx #255
.inner: nop
        dex
        bne .inner
        dey
        bne wait
        rts

show:   lda PPUSTAT
.blank: lda PPUSTAT
        bpl .blank
        lda #0
        sta PPUADDR
        sta PPUADDR
        sta SCROLL
        sta SCROLL
        sta PPUCTRL
        lda #$0A
        sta PPUMASK
        rts
hide:   lda PPUSTAT
.blank: lda PPUSTAT
        bpl .blank
        lda #0
        sta PPUMASK
        rts

; the character A at ROW and COLUMN, with the picture off
glyph:  pha
        lda ROW
        lsr a
        lsr a
        lsr a
        ora #$20
        sta PPUADDR
        lda ROW
        asl a
        asl a
        asl a
        asl a
        asl a
        ora COLUMN
        sta PPUADDR
        pla
        sta PPUDATA
        rts

; the colours, empty names and the letters' tiles
screen: lda #$3F
        sta PPUADDR
        lda #0
        sta PPUADDR
        ldx #4
.colour: lda colours-1,x
        sta PPUDATA
        dex
        bne .colour
        lda #0
        sta PPUADDR
        sta PPUADDR
        tax
        ldy #2                  ; the tiles before the letters
.empty: sta PPUDATA
        inx
        bne .empty
        dey
        bne .empty
        lda #lo(tiles)
        sta WHERE
        lda #hi(tiles)
        sta WHERE+1
        ldx #4
        ldy #0
.tile:  lda (WHERE),y
        sta PPUDATA
        iny
        bne .tile
        inc WHERE+1
        dex
        bne .tile
        lda #$20
        sta PPUADDR
        lda #0
        sta PPUADDR
        ldy #8
        tax
.clear: sta PPUDATA
        inx
        bne .clear
        dey
        bne .clear
        rts

nothing: rti
colours: db $30,$30,$30,$0F
written: db 3,$5A,2,"WRITTEN ",0,$60,0,0,0
bends:  db 0,1,1,1,1,1,1,1,1,0,7,7,7,7,7,7
        db 7,7,7,7,7,7,7,7,7,0,1,1,1,1,1,1

        include "../common/say6502.asm"
        align 256
tiles:  font 16

        org $FFFA
        dw nothing,start,nothing
