; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our program for Scrabble Lexor's MB8841. The first of the eight places shows what the buttons answer, on the bars that
; R0 to R11 light; the others show patterns that change with each round, so every bar gets its turn. The loudspeaker
; gets a tone from both of its pins, and the timer sets the pace. The memory:
;   0: the place, 8 to 15   1: the round   8 to 10: what the buttons answered

        cpu mb8841
        org 0
start:  lxi 0
        lyi 0
        li 8
        stic
        li 0
        stic
        en $80                  ; the timer counts the clock

next:   call dark
        lyi 0
        l
        outo
        ci 8
        jpl bars                ; not the first
        lyi 8
        l
        outr
        lyi 9
        l
        outr
        lyi 10
        l
        outr
        jpl shown

bars:   lyi 1
        l
        lyi 0
        outr
        ai 5
        lyi 1
        outr
        neg
        lyi 2
        outr
        lyi 0
        tbit 0
        jpl even
        li 8                    ; R14 low
        jpl last
even:   li 4                    ; R15 low
last:   lyi 1
        tbit 0
        jpl sent
        ai 3
        nop
sent:   lyi 3
        outr

shown:  li 15                   ; wait for the timer
        tath
        li 12
        tatl
        tstv
        nop
wait:   tstv
        jpl wait

        call dark               ; ask for the buttons
        lyi 8
        li 15
        stic
        stic
        stic
        li 14
        outp
        call read
        li 13
        outp
        call read
        li 11
        outp
        call read
        li 7
        outp
        call read
        li 15
        outp
        li 7                    ; R15 low, for the fifth line
        lyi 3
        outr
        call read
        li 15
        lyi 3
        outr

        lyi 0                   ; the next place
        icm
        jpl next
        li 8
        stic
        icm                     ; and the next round
        jpl next
        jpl next

read:   lyi 8
more:   inr
        and
        nop
        st
        icy
        cyi 11
        jpl more
        rts

dark:   li 15
        lyi 0
black:  outr
        icy
        cyi 4
        jpl black
        rts
