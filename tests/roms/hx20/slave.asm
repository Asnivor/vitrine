; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our own ROM for the Epson HX-20's second processor, which has the speaker, the printer and the recorders. It answers each
; byte from the main processor: a T after a tone and a P after a printed line, if its own memory and the printer are good,
; and anything else turned round.

        cpu 6801
        include "../common/names6801.asm"
OFF     equ $10                 ; the first port with the printer's motor off
SPEAKER equ $20
FAULTS  equ $84
EDGES   equ $85

        org $F000
start:  sei
        ldaa #OFF
        staa PORT1
        ldaa #$3F
        staa DIR1
        ldaa #$03               ; the recorder off, nothing to send, and the power on
        staa PORT3
        ldaa #$DB
        staa DIR3
        clr PORT4
        clra                    ; its 128 bytes are all the memory it has
        ldx #$0080
.byte:  ldab #1
.bit:   stab 0,x
        cmpb 0,x
        beq .good
        inca
.good:  aslb
        bne .bit
        inx
        cpx #$0100
        bne .byte
        lds #$00FF
        staa FAULTS
        ldaa #$10
        staa DIR2
        staa PORT2
        ldaa #$04
        staa RATE
        ldaa #$0A
        staa SERIAL

wait:   ldaa SERIAL
        bpl wait
        ldaa RECEIVED
        cmpa #'T'
        beq tone
        cmpa #'P'
        beq printer
        coma
answer: ldab SERIAL
        bitb #$20
        beq answer
        staa SEND
        bra wait
checked: tst FAULTS
        beq answer
        clra
        bra answer

tone:   psha
        ldab #100               ; falling
.wave:  ldaa #SPEAKER|OFF
        staa PORT1
        bsr .hold
        ldaa #OFF
        staa PORT1
        bsr .hold
        incb
        bne .wave
        pula
        bra checked
.hold:  pshb
.wait:  decb
        bne .wait
        pulb
        rts

; the motor on for 300 of the printer's dots, with its four heads in turns
printer: psha
        clr PORT1
        ldd #300
        std EDGES
.edge:  ldab PORT1
        ldx #0
.same:  dex
        beq .stuck
        tba
        eora PORT1
        bpl .same
        ldd EDGES
        subd #1
        std EDGES
        beq .done
        lsrb
        lsrb
        andb #$0F
        stab PORT1
        bra .edge
.stuck: inc FAULTS
.done:  ldaa #OFF
        staa PORT1
        pula
        bra checked

none:   rti
        org $FFEE
        dwbe none,none,none,none,none,none,none,none,start
