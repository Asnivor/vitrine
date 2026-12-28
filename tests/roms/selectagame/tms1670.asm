; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our cartridge for the Select-A-Game with a TMS1670. It lights the grids on R1 to R12 in turns: half of the time with the pin's
; number on the plates, and half with what the buttons answer. Visitors' button 6 sounds. The output array is in outputs.py.
; File 0 of the memory has the pins' numbers, file 1 their buttons.

        cpu tms1100

        org 0
        ds $3C0, $0F

        org $3C0
        tcy 0                   ; the status latch is 0, for the outputs
        cla
        ynea
        ldx 0
fill:   tya
        tam
        iyc
        ynec 0
        br fill
        tcy 13                  ; the plates 2 and 3
        setr
        tcy 14
        setr
scan:   ldx 0
        tcy 1
pin:    tma
        tdo
        setr
        tka
        tka
        tka
        tka
        tka
        tka
        tdo
        tka
        tka
        tka
        tka
        tka
        ldx 1
        tam
        ldx 0
        rstr
        iyc
        ynec 13
        br pin
        ldx 1
        tcy 6                   ; the first line of buttons is on R6
        tbit1 1
        br sound
        br scan
sound:  tcy 0
        setr
        tka
        tka
        tka
        tka
        rstr
        br scan
