; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; What our test ROMs for Commodore's disk drives share: 2K that fill the drive's ROM. The drive tests its RAM and its
; two input and output chips, then sends what it found by the bus for ever, in a way of our own that needs no
; addressing: a letter's bits on DATA, lowest first, each there while CLK is low. A 0 ends the text, and a pause of
; 20 ms goes before the next. drive6502.asm is what listens. The including program gives:
;   VARS        9 bytes of page 0, and RAM_SKIP for ram6502.asm
;   RAM_END     the page after its RAM
;   BUS         the port, with IDLE for both lines high, and the bits ONE and CLK that change with DATA's and CLK's
;   WAIT        12 for each MHz
;   chips       tries the chips and lets go of the bus: A is 0 if they are good
;   t_chips     their name, in the page $FE00
        cpu 6502
PTR     equ VARS
FIRST   equ VARS+2
LAST    equ VARS+3
ERRORS  equ VARS+4
SHIFT   equ VARS+5
PLACE   equ VARS+6
RAM     equ VARS+7
CHIPS   equ VARS+8

        org $F800
start:  sei
        cld
        include "ram6502.asm"
        sta RAM
        lda #2
        ldx #RAM_END
        jsr region
        ora RAM
        sta RAM
        jsr chips
        sta CHIPS

again:  ldx #0                  ; 20 ms
.quiet: jsr bit_time
        inx
        bne .quiet
        lda RAM
        ldx #lo(t_ram)
        jsr result
        lda CHIPS
        ldx #lo(t_chips)
        jsr result
        lda #0
        jsr send
        jmp again

; the text at X, and then GOOD if A is 0
result: pha
        jsr string
        pla
        beq .good
        ldx #lo(t_fault)
        db $2C                  ; skips the next instruction
.good:  ldx #lo(t_good)
string: stx PLACE
.next:  ldx PLACE
        inc PLACE
        lda texts,x
        beq .end
        jsr send
        jmp .next
.end:   rts

send:   sta SHIFT
        ldy #8
.bit:   lda #0
        lsr SHIFT
        bcc .zero
        lda #ONE
.zero:  eor #IDLE^CLK
        sta BUS
        jsr bit_time
        jsr bit_time
        eor #CLK
        sta BUS
        jsr bit_time
        jsr bit_time
        dey
        bne .bit
        ldy #20                 ; time to show the letter
.gap:   jsr bit_time
        dey
        bne .gap
        rts

; 80 microseconds or so; it keeps everything but the flags
bit_time: pha
        lda #WAIT
        sec
.wait:  sbc #1
        bne .wait
        pla
        rts

        include "region6502.asm"

nothing: rti

        org $FE00
texts:
t_ram:  db "RAM ",0
t_good: db "GOOD",0
t_fault: db "FAULT",0

        org $FFFA
        dw nothing
        dw start
        dw nothing
