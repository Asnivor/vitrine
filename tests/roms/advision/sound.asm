; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our program for the Adventure Vision's COP411. The order on L0 to L3: with bit 1 it sounds a tone, and with bit 2 that is
; quieter.

        cpu cop400
        org 0
start:  clra
        lei 0
        lbi 0,11
        stii 1                  ; what G shows, for the two halves of the tone
        stii 0
round:  lbi 0,9
        inl
        x 0
        skmbz 2
        jmp quiet
        lbi 0,10
        obd                     ; D0 low: loud
        jmp tone
quiet:  lbi 0,9
        obd
tone:   lbi 0,9
        skmbz 1
        jmp sounds
        jmp round
sounds: lbi 0,11
        omg
        jsr pause
        lbi 0,12
        omg
        jsr pause
        jmp round

pause:  clra
longer: nop
        aisc 1
        jmp longer
        ret
