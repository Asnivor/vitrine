; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our program for an R-Zone cartridge with an SM510: the console's buttons through its shift register, a tone while a
; direction is held, the lamp until Power Off, and a count of seconds. It is written in the order that it runs in;
; asm.py --scattered puts it where the chip looks for it.
;
; What the display shows, by its memory: $60 to $6D the buttons in the register's order, $70 the seconds.
; python tools/testrom/asm.py tests/roms/rzone/sm510.asm tests/roms/rzone/sm510.bin --size 0x1000 --scattered

        cpu sm510
        org $000
        ds 64, 0

        org $400                ; a halt would end here
        tl main

        org $800
main:   lax 0                   ; R2 low: the register takes the buttons
        atr
        lax 2
        atr
        lbl $60
bit:    kta
        exc 0
        ws                      ; the lamp on, the clock low
        wr                      ; the clock high
        incb                    ; skips after the row's end
        t bit
        lbl $61
        tmi 0
        tl quiet
        lax 3
        atr
        tl wait
quiet:  tl second

        org $840
wait:   lbl $7F
        lax 0
        exc 0
again:  lda 0
        adx 1
        t more
        tl second
more:   exc 0
        t again

        org $880
second: tis                     ; skips while no second is over
        tl count
        lbl $6B                 ; Power Off
        tmi 0
        tl main
        wr
        wr
        tl off
off:    lbl $70                 ; dark from here on
        sm 3
        wr
        t off

        org $8C0
count:  lbl $70
        lda 0
        adx 1
        skip
        exc 0
        tl main

        org $DC0
        lbl $70
        lax 0
        exc 0
        tl main
