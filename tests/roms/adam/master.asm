; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The ADAM's test ROMs: the network's master, a 6801 that reads and writes the Z80's memory. It waits there for a word, then
; asks each device in turn and puts what it says at a place of its own, copies eight bytes from one place to another, and
; counts the rounds and the answers that didn't come. device.asm has the network's words, adam.asm the places.
        cpu 6801
        include "../common/names6801.asm"
PORT3C  equ $0F
MAIL    equ $9000
AT      equ $80
FROM    equ $82
LEFT    equ $84
ROUNDS  equ $85
LOST    equ $86
UPPER   equ $87
PLACE   equ $88

        org $F800
start:  sei
        lds #$FF
        ldaa #$05               ; no DMA
        staa PORT2
        staa DIR2
        ldaa #$FF
        staa PORT1
        staa DIR1
        staa DIR4
        ldaa #$04
        staa RATE
        ldaa #$0A
        staa SERIAL
        clra
        staa ROUNDS
        staa LOST
.word:  ldx #MAIL
        ldd #$4E45              ; "NE"
        bsr .two
        bne .word
        ldd #$5421              ; "T!"
        bsr .two
        bne .word

.round: ldx #devices
.device: ldaa 0,x
        beq .done
        ldab 1,x
        stab LEFT
        stx FROM
        ldx 2,x
        stx AT
        jsr put
        bcs .next
.byte:  jsr take
        bcs .next
        asla
        asla
        asla
        asla
        staa UPPER
        jsr take
        bcs .next
        oraa UPPER
        ldx AT
        bsr write
        stx AT
        dec LEFT
        bne .byte
.next:  ldx FROM
        ldab #4
        abx
        bra .device
.done:  ldx #MAIL+8
.copy:  bsr read
        stx AT
        ldab #7
        abx
        bsr write
        ldx AT
        cpx #MAIL+16
        bne .copy
        inc ROUNDS
        ldx #MAIL+4
        ldaa ROUNDS
        bsr write
        ldaa LOST
        bsr write
        bra .round
.two:   std AT                  ; the next two bytes, whether they are D
        bsr read
        cmpa AT
        bne .not
        bsr read
        cmpa AT+1
.not:   rts

; A to the Z80's memory at X, and X the next
write:  psha
        bsr place
        ldaa #$10               ; the strobe with a byte out
        staa PORT3C
        ldaa #$FF
        staa DIR3
        clra
        staa PORT2
        pula
        staa PORT3
        bra over
place:  stx PLACE
        ldaa PLACE
        staa PORT1
        ldaa PLACE+1
        staa PORT4
        rts
; and from there to A: the first time the byte is only fetched
read:   bsr place
        ldaa #$08               ; the strobe with a byte in, which is kept when it comes
        staa PORT3C
        clra
        staa DIR3
        ldaa #$04
        staa PORT2
        ldaa PORT3
        ldaa PORT3
over:  ldab #$05
        stab PORT2
        inx
        rts
put:    ldab SERIAL             ; A onto the line, and back
        bitb #$20
        beq put
        staa SEND
; a byte from the line; the carry if none came in time
take:   ldx #1500
.wait:  ldab SERIAL
        bitb #$C0
        bne .there
        dex
        bne .wait
        inc LOST
        sec
        rts
.there: ldaa RECEIVED
        bitb #$40
        bne .wait
        clc
        rts

devices: db $81,14
        dwbe MAIL+$20
        db $82,3
        dwbe MAIL+$30
        db $83,5
        dwbe MAIL+$40
        db $84,5
        dwbe MAIL+$48
        db $85,4
        dwbe MAIL+$50
        db 0

        org $FFF0
        dwbe start,start,start,start,start,start,start,start
