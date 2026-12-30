; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our cartridge for the Select-A-Game with an HD38800. It lights the grids on the pins D1 to D12 in turns, with a pattern of
; the pin's number on the plates. The plates 4 to 6 show instead which buttons answer on D13 to D15, and visitors' button 6 sounds.
; The files 0 to 3 of the memory have what the ports R0 to R3 show for each pin.

        cpu hmcs40

        org 0
        ds $80, 0

        org $080
scan:   lyi 1
pin:    lxi 0
        lam
        lra 0
        lxi 1
        lam
        lra 1
        lxi 2
        lam
        lra 2
        lxi 3
        lam
        lra 3
        sed
        lxi 1
        lay                     ; the pointer is wanted for the pins
        lba
        lyi 13
        td
        br yes13
        lab
        lya
        rem 0
        br try14
yes13:  lab
        lya
        sem 0
try14:  lyi 14
        td
        br yes14
        lab
        lya
        rem 1
        br try15
yes14:  lab
        lya
        sem 1
try15:  lyi 15
        td
        br yes15
        lab
        lya
        rem 2
        jmp rest
yes15:  lab
        lya
        sem 2
        jmp rest

        org $0C0
rest:   lbi 15
wait:   decb
        br wait
        red
        iy
        ynei 13
        br more
        lxi 1
        lyi 7                   ; the first line of buttons is on D7
        tm 1
        br sound
        jmp scan
more:   jmp pin
sound:  sedd 0
        lbi 15
hold:   decb
        br hold
        redd 0
        jmp scan

        org $7C0
        lxi 0
        lyi 0
first:  lay
        lmaiy
        br first
        lxi 1
second: lai 0
        lmaiy
        br second
        lxi 2
third:  lay
        nega
        lmaiy
        br third
        lxi 3
fourth: lay
        lmaiy
        br fourth
        jmp scan
