; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; What the four devices on the ADAM's network have in common. The words on the line are our own: a byte with bit 7 is the
; number of the device that is to answer; the answer is bytes in halves of four bits, the upper first. Every device hears
; every byte, its own too. The device's file has `begin`, which sets WHO and its ports, and `answer`, which calls `send`.
PORT3C  equ $0F
MAGIC   equ $80                 ; whether it has run before
RESETS  equ $82                 ; how often it was started again
WHO     equ $83
LOCAL   equ $84                 ; the device's own, from here

        org $F800
start:  sei
        lds #$FF
        ldx MAGIC
        cpx #$4E45
        beq .again
        ldx #$4E45
        stx MAGIC
        clr RESETS
        bra .begin
.again: inc RESETS
.begin: jsr begin
        ldaa #RATED             ; which clock the serial port has, by the file that includes this one
        staa RATE
        ldaa #$0A
        staa SERIAL
.wait:  bsr receive
        cmpa WHO
        bne .wait
        ldaa RESETS
        bsr send
        jsr answer
        bra .wait

receive:                        ; the next byte to A
        ldab SERIAL
        bitb #$C0
        beq receive
        ldaa RECEIVED
        bitb #$40
        bne receive
        rts

send:   psha                    ; A in halves; B is lost
        lsra
        lsra
        lsra
        lsra
        bsr .half
        pula
        anda #$0F
.half:  ldab SERIAL
        bitb #$20
        beq .half
        staa SEND
        bra receive             ; it comes back
