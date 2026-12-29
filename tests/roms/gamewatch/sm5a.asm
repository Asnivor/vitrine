; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our program for the games with an SM5A: the memory's test, the keys of three strobes, the pins, a count of seconds and
; the halt. It is written in the order that it runs in; asm.py --scattered puts it where the chip looks for it.
;
; The display's nine outputs are, from the first: the keys of the strobes R2 to R4, the pins B and BA, that the memory
; is good, the seconds as a digit in two halves, and twice a pattern. In the memory they are $00 to $05.

        cpu sm5a

; ---- a halt ends here ----
        org $000
        go main

        org $080                ; page 2: a strobe after the other, low in R for high at the pin
main:   lax 13
        atr
        kta
        lbl $00
        exc 0
        lax 11
        atr
        kta
        lbl $01
        exc 0
        lax 7
        atr
        kta
        lbl $02
        exc 0
        lbl $03
        sm 0
        tb
        rm 0
        sm 1
        tal
        rm 1
        go noise

        org $0C0                ; page 3: with any key down, the sound changes with each time round
noise:  lbl $00
        lax 0
        tam
        tr loud
        incb
        tam
        tr loud
        incb
        tam
        tr loud
        lax 15
        atr
        go show
loud:   lbl $10
        tmi 0
        tr up
        rm 0
        lax 14
        atr
        go show
up:     sm 0
        lax 15
        atr
        go show

        org $100                ; page 4: the nine outputs go in from the last one
show:   lbl $00
        trs put
        trs put
        trs put
        trs put
        trs put
        lda 0
        dtw
        comcn                   ; the digit's other half
        dtw
        comcn
        lax 5
        ws
        wr
        tw
        tis                     ; skips while no second is over
        tr count
        go main
count:  go second

        org $140                ; page 5
second: lbl $05
        lda 0
        adx 1
        skip
        exc 0
        lax 3
        tam
        tr on
        lax 1                   ; the third second: all strobes on, and halt until a key or the next
        atr
        cend
on:     go main

; ---- the start ----
        org $3C0
        lbl $10                 ; a row of the memory, up to its eighth cell and down again
        lax 9
        exci 0
        lax 9
        exci 0
        lax 9
        exci 0
        lbl $10
        lax 9
        tam
        tr bad
        incb
        tam
        tr bad
        incb
        tam
        tr bad
        lbl $04                 ; good
        sm 0
        sm 1
        sm 2
        sm 3
bad:    go main

; ---- the subroutine: a cell of the memory into the display, and on to the next ----
        org $400
put:    lda 0
        tmi 3
        tr three
        ws
        incb
        rtn0
three:  wr
        incb
        rtn0
