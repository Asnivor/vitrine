; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our program for the games with an SM511 or SM512: the memory's test, the keys of three strobes, the pins, a melody, a
; count of seconds and the halt. It is written in the order that it runs in; asm.py --scattered puts it where the chip looks for it.
;
; What the display shows, by its memory: $60 to $62 the keys of the strobes, $63 the pins B and BA, $64 the seconds,
; $65 that the memory is good, $66 the seven that two calls make, and a column of $70 for each second so far.
; The SM512 has a third part of the display in $50, with the same columns. The segments bs show a pattern that blinks.

        cpu sm511
        org $000
        ds 64, 0

; ---- a halt ends here ----
        org $400
        tl main

        org $800                ; the main loop: a strobe after the other
main:   wr
        wr
        wr
        wr
        wr
        wr
        wr
        ws                      ; S1
        ptw
        kta
        lbl $60
        exc 0
        wr                      ; S2
        ptw
        kta
        lbl $61
        exc 0
        wr                      ; S3
        ptw
        kta
        lbl $62
        exc 0
        lax 0                   ; is any key down?
        lbl $60
        tam
        t loud
        incb
        tam
        t loud
        incb
        tam
        t loud
        rme
        tl pins
loud:   sme
        tmel                    ; the melody's end: from the start
        tl pins
        pre 0
        tl pins

        org $840
pins:   lbl $63
        sm 0
        tb
        rm 0
        sm 1
        tal
        rm 1
        tis                     ; skips while no second is over
        tl second
        tl main

        org $880
second: lbl $64
        lda 0
        adx 1
        rc
        exc 0
        lda 1                   ; and in the row for $70 the column of that number
        exbla
        sm 0
        sm 1
        sm 2
        sm 3
        lbl $64                 ; and in $50
        lda 0
        lbl $50
        exbla
        sm 0
        sm 1
        sm 2
        sm 3
        lbl $64
        lax 3
        tam
        tl main
        ws                      ; the third second: all strobes on, and halt until a key or the next
        ws
        ws
        ptw
        cend

; ---- the start ----
        org $DC0
        clkhi
        lax 5                   ; bs
        atl
        lax 3
        atfc
        lax 6
        atx
        pre 0
        dta
        rot
        lbl $00                 ; a row of the memory, up and down
write:  lax 5
        exci 0
        t write
        lbl $00
read:   lax 5
        tam
        t bad
        incb
        t read
        lbl $65                 ; good
        sm 0
        sm 1
        sm 2
        sm 3
bad:    lax 0                   ; subroutines, two deep
        tml one
        lbl $66
        exc 0
        tl main

        org $0C0                ; page 3
one:    adx 1
        tml two
        lax 0                   ; which the second call's return skips
        adx 4
        rtn0
        org $040                ; page 1
two:    adx 2
        rtn1
