; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The clock card's firmware, for slot 5: ProDOS's clock driver calls $C50B with the form it wants in A and then $C508, which
; puts the date and time at $0200 (ProDOS 8 Technical Reference Manual, 6.1). BASIC reads the same line with IN#5 and INPUT.
; Our own. After a change:
;   python tools/testrom/asm.py src/devices/bus/apple2/clock_card/firmware.asm firmware.bin --size 256
; and put the bytes in firmware.h.

        cpu 6502

line    equ $0200
output  equ $36                 ; where the ROM sends characters
clock   equ $c0d0               ; write: data 1, clock 2, strobe 4, command 8 to 32; read: the chip's data in bit 7
length  equ 17

        org $c500
        php                     ; ProDOS knows the card by bytes 0, 2, 4 and 6
        sei
        plp
        bit $ff58               ; an RTS in every ROM, whose bit 6 is set
        bvs called
        jmp read                ; $C508: the time to $0200
        rts                     ; $C50B: which form; there is one here

called: pha                     ; PR#5 has no use: a character goes to the screen as before
        lda output
        bne .input
        lda output+1
        cmp #hi(called)
        bne .input
        lda #$f0
        sta output
        lda #$fd
        sta output+1
        pla
        jmp (output)
.input: pla

read:   lda #$18                ; the chip's "time read", then "register shift"
        jsr strobe
        lda #$08
        jsr strobe
        ldx #9                  ; ten digits, the seconds' first
digit:  lda #$08                ; four bits come in from the left until this one falls out
.bit:   clc
        bit clock
        bpl .put
        sec
.put:   ror a
        ldy #$0a
        sty clock
        ldy #$08
        sty clock
        bcc .bit
        lsr a
        lsr a
        lsr a
        lsr a
        ldy places,x
        cpx #0
        beq month
        ora #$b0
        sta line,y
        dex
        bpl digit

month:  ldx #$b0                ; a number from 1 to 12
        cmp #10
        bcc .tens
        sbc #10
        inx
.tens:  ora #$b0
        sta line+1
        stx line
        lda #$b0                ; the weekday, from 00 for Sunday
        sta line+3
        lda #$ac
        ldy #14
.comma: sta line,y
        dey
        dey
        dey
        bpl .comma
        ldx #length
        lda #$8d
        sta line,x
        rts

strobe: sta clock
        ora #$04
        sta clock
        and #$fb
        sta clock
        rts

; where each digit goes in "MM,WW,DD,HH,MM,SS", from the month to the seconds' units
places: db 1,4,6,7,9,10,12,13,15,16

        ds $c600-$
