; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The ADAM's test ROMs: the printer's 6801. It turns the carriage's motor and the wheel's, and answers with how often
; each one's switch changed, and with its inputs.
        cpu 6801
        include "../common/names6801.asm"
RATED   equ $04                 ; a sixteenth of the clock
        include "device.asm"
CARRIAGE equ LOCAL
WHEEL   equ LOCAL+1
BEFORE  equ LOCAL+2
STEPS   equ LOCAL+3

begin:  ldaa #$85
        staa WHO
        clra
        staa DIR4
        staa CARRIAGE
        staa WHEEL
        ldaa #$FF
        staa DIR1
        ldaa #$11
        staa PORT1
        ldaa PORT4
        staa BEFORE
        ldaa #32
        staa STEPS
        ldx #.turns
.step:  ldaa 0,x
        inx
        staa PORT1
        ldab #0
.pause: decb
        bne .pause
        ldaa PORT4
        tab
        eora BEFORE
        stab BEFORE
        bita #$10
        beq .wheel
        inc CARRIAGE
.wheel: bita #$40
        beq .same
        inc WHEEL
.same:  dec STEPS
        beq .end
        cpx #.turns_end
        bne .step
        ldx #.turns
        bra .step
.end:   rts
.turns: db $12,$14,$18,$11, $21,$41,$81,$11
.turns_end:

answer: ldaa CARRIAGE
        jsr send
        ldaa WHEEL
        jsr send
        ldaa PORT4
        jmp send

        org $FFF0
        dwbe start,start,start,start,start,start,start,start
