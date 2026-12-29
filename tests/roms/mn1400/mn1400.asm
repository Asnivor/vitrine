; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our program for the games on an MN1400. It raises the pins of C one after another, each together with a digit on D and
; on E that grows from round to round, so every light and the loudspeaker get their turn however a game has wired them.
; What the buttons answer on A, B and the sense pins is added up and shown on D and E too. The memory's first digits:
;   0: the pin of C   1: the number   2: what the buttons answered

        cpu mn1400
        org 0
start:  li 0
        std 0
        std 1
        std 2
round:  ld 0
        tay
        sco                     ; this pin of C as well as the last one
        ld 1
        rp
        otd
        ote
        cal wait
        cal answers
        ld 2
        sp                      ; the other half of the array
        otd
        cpl
        ote
        cal wait
        ld 0
        tay
        rco
        ai 1
        ci 12
        bnz next
        li 0
next:   std 0
        bnz round
        ld 1
        ai 1
        std 1
        cco
        jmp round

answers: lx 0
        ly 2
        ina
        rc
        a                       ; and what is there, with the carry
        st
        inb
        rc
        a
        st
        bn0 second
        icm
second: bn1 shown
        icm
        icm
shown:  ret

        org $100
wait:   lx 1
        ly 0
        li 8
        st
outer:  li 0
inner:  ai 1
        bnz inner
        icm
        bnz outer
        ret
