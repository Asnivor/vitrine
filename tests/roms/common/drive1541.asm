; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for a Commodore 1541: 2K that fill its 16K. The drive tests its RAM and its two 6522s, then
; sends what it found by the serial bus for ever, in a way of our own that needs no addressing: a letter's bits on
; DATA, lowest first, each there while CLK is low. A 0 ends the text, and a pause of 20 ms goes before the next.
; drive6502.asm is what listens.
        cpu 6502
PTR     equ $00
FIRST   equ $02
LAST    equ $03
ERRORS  equ $04
SHIFT   equ $05
PLACE   equ $06
RAM     equ $07
VIAS    equ $08
BUS     equ $1800               ; the first 6522: bit 1 pulls DATA down and bit 3 CLK
MOTOR   equ $1C00
RAM_SKIP equ 0

        org $F800
start:  sei
        cld
        include "ram6502.asm"
        sta RAM
        lda #2
        ldx #8
        jsr region
        ora RAM
        sta RAM
        lda #0
        sta BUS
        sta MOTOR
        lda #$1A
        sta BUS+2
        lda #$6F                ; the motor, the head and the lamp go out
        sta MOTOR+2
        lda #8                  ; the lamp on
        sta MOTOR
        lda #$5A                ; a latch in each 6522
        sta BUS+6
        eor #$FF
        sta MOTOR+6
        lda BUS+6
        eor #$5A
        sta VIAS
        lda MOTOR+6
        eor #$A5
        ora VIAS
        sta VIAS

again:  ldx #0                  ; 20 ms
.quiet: jsr bit_time
        inx
        bne .quiet
        lda RAM
        ldx #lo(t_ram)
        jsr result
        lda VIAS
        ldx #lo(t_via)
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
        lda #2
.zero:  ora #8
        sta BUS
        jsr bit_time
        jsr bit_time
        and #2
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

; 80 cycles or so; it keeps everything but the flags
bit_time: pha
        lda #12
        sec
.wait:  sbc #1
        bne .wait
        pla
        rts

        include "region6502.asm"

nothing: rti

        align 256
texts:
t_ram:  db "RAM ",0
t_via:  db " VIA ",0
t_good: db "GOOD",0
t_fault: db "FAULT",0

        org $FFFA
        dw nothing
        dw start
        dw nothing
