; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our program for an R-Zone cartridge with an SM512, which has the console's lines at S: the buttons through the shift
; register, a tone at S3 while a direction is held, a melody at R while A is, the lamp, and a count of seconds. It is
; written in the order that it runs in; asm.py --scattered puts it where the chip looks for it.
;
; What the display shows, by its memory: $60 to $6D the buttons in the register's order, $70 the seconds.
; python tools/testrom/asm.py tests/roms/rzone/sm512.asm tests/roms/rzone/sm512.bin --size 0x1000 --scattered

        cpu sm511
        org $000
        ds 64, 0

        org $400                ; a halt would end here
        tl main

        org $800
main:   ws                      ; the lamp, and S1 low: the register takes the buttons
        wr
        wr
        wr
        ptw
        ws
        wr
        wr
        ws
        ptw
        lbl $60
bit:    kta
        exc 0
        ws                      ; the clock high
        wr
        ws
        ws
        ptw
        ws                      ; and low
        wr
        wr
        ws
        ptw
        incb                    ; skips after the row's end
        t bit
        lbl $61
        tmi 0
        tl quiet
        ws
        ws
        wr
        ws
        ptw
        tl wait
quiet:  tl tune

        org $840
wait:   lbl $7F
        lax 0
        exc 0
again:  lda 0
        adx 1
        t more
        tl tune
more:   exc 0
        t again

        org $880
tune:   lbl $65
        tmi 0
        tl still
        sme
        tmel
        tl second
        pre 0
        tl second
still:  rme
        tl second

        org $8C0
second: tis                     ; skips while no second is over
        tl count
        tl main
count:  lbl $70
        lda 0
        adx 1
        rc                      ; for ADX to skip
        exc 0
        tl main

        org $DC0
        lbl $70
        lax 0
        exc 0
        tl main
