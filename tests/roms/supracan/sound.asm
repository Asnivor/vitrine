; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own 16K for the Super A'Can's sound processor, in the place of UMC's: what its memory begins with. The 68000
; puts the vectors at FFFAh and starts it. It
;   answers each byte at 404h with all its bits turned round;
;   counts the second mailbox's bytes, the 68000's calls, the timer's and the stream's interrupts;
;   reads both controllers in each picture;
;   plays a scale on a voice with an envelope, and a stream once, when 405h asks.
        cpu 65c02
PADS    equ $0200               ; four bytes: the first controller's two, the second's
PICTURES equ $0204
TIMES   equ $0210               ; the timer's
SECOND  equ $0212
CALLS   equ $0213
STREAMS equ $0214
NOTE    equ $0215
INDEX   equ $0420
DATA    equ $0422

        org 0
        db 0
        org $1000
start:  sei
        ldx #$FF
        txs
        ldx #5                  ; the counts; the memory begins with what the ROM has there
.clear: stz TIMES,x
        dex
        bpl .clear
        inx
.next:  lda setup,x
        cmp #$FF
        beq .ready
        sta INDEX
        lda setup+1,x
        sta DATA
        inx
        inx
        bra .next
.ready: lda #$EC                ; the timer, the streams, a call, both messages
        sta $0410
        cli
.loop:  wai
        bra .loop

irq:    pha
        phx
        lda $0411
        bit #$08
        beq .second
        pha
        lda $0404
        eor #$FF
        sta $040A
        pla
.second: bit #$04
        beq .called
        pha
        lda $0405
        inc SECOND
        ldx #0                  ; the stream: voice 1
.on:    lda stream,x
        cmp #$FF
        beq .played
        sta INDEX
        lda stream+1,x
        sta DATA
        inx
        inx
        bra .on
.played: pla
.called: bit #$20
        beq .stream
        pha
        lda $040A
        inc CALLS
        pla
.stream: bit #$40
        beq .timer
        pha
        lda #$16
        sta INDEX
        lda DATA
        lda #$17
        sta INDEX
        lda #$01                ; off
        sta DATA
        inc STREAMS
        pla
.timer: bit #$80
        beq .done
        lda #$14
        sta INDEX
        lda DATA
        inc TIMES
        lda TIMES
        and #$1F
        bne .done
        lda NOTE
        inc
        and #7
        sta NOTE
        asl
        tax
        lda #$20
        sta INDEX
        lda scale,x
        sta DATA
        lda #$30
        sta INDEX
        lda scale+1,x
        sta DATA
        lda #$17
        sta INDEX
        lda #$F0
        sta DATA
.done:  plx
        pla
        rti

nmi:    pha
        phx
        phy
        lda #$0F                ; clear what they sent, and latch them
        sta $0407
        lda #$3F
        sta $0407
        lda #$3C
        sta $0407
        lda #$3F
        sta $0407
        ldx #0
.half:  ldy #8
.bit:   lda #$33
        sta $0407
        lda #$3F
        sta $0407
        dey
        bne .bit
        lda $0402
        sta PADS,x
        lda $0403
        sta PADS+2,x
        inx
        cpx #2
        bne .half
        inc PICTURES
        ply
        plx
        pla
        rti

; a register and what goes into it
setup:  db $20,$85,$30,$02,$40,$02,$50,$00,$60,$00,$70,$80
        db $A0,$1A,$B0,$12,$C0,$0C,$D0,$48,$E0,$FC
        db $11,$09,$12,$E4      ; 7159 times five clocks: a hundred in a second
        db $14,$C0,$17,$F0,$FF
stream: db $21,$00,$31,$04,$51,$06,$61,$00,$71,$80,$91,$01,$E1,$3F,$17,$F1,$FF
scale:  dw $0285,$02D5,$032D,$035E,$03C8,$043F,$04C4,$050A

        org $2000               ; 40h samples of a sine; build.py puts them here
        ds $200
        org $3FFF
        db 0
