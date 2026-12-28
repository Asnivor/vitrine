; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our program for the games on an MM5799. It puts every digit on DO one after another, and with each a figure from the
; output array and then the bare number that grows from round to round, on the segments; the flags change with it. So every
; light and the loudspeaker get their turn, however a game has wired them. What the buttons answer on K, INB and F1 is
; added up and shown too. The memory, in row 0:
;   12: the number   13: what the buttons answered   14: the digit

        cpu mm5799
NUMBER  equ 12
SUM     equ 13
DIGIT   equ 14

        org 0
start:  lb 0,NUMBER
        lm 0
        lm 0
        lm 0
round:  lb 0,NUMBER
        mta 0
        adx 1                   ; skips the next without a carry
        nop
        exc 0
        tm 0                    ; the flags follow the number's lowest bit
        go high
        ldf 15,0
        go step
high:   ldf 15,15
step:   lb 0,DIGIT
        mta 0
        atb
        btd
        lb 0,NUMBER
        mta 0
        lb 0,SUM
        ad
        dsps
        call wait
        lg answers

        org $40
answers: read
        lb 0,SUM
        ad
        exc 0
        tin                     ; skips the next while INB is low
        go one
        go flag
one:    mta 0
        adx 1
        nop
        exc 0
flag:   tf 1                    ; likewise with F1
        go two
        go bare
two:    mta 0
        adx 3
        nop
        exc 0
bare:   lb 0,SUM
        mta 0
        hxa
        lb 0,NUMBER
        mta 0
        sc
        dspa                    ; Sp is off with the carry
        rsc
        call wait
        lb 0,DIGIT
        mta 0
        adx 1
        go last
        exc 0
        lg step
last:   exc 0
        lg round

        org $780                ; where a `go` of the last page leads
loop:   adx 1
        go done
        go loop
done:   ret

        org $7C0
wait:   0ta
        go loop
