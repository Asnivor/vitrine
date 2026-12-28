; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our program for the COP411 of Turtles and Stargate. SK, the loudspeaker, falls and rises, after a time that comes from
; the order on L0 to L3. G, which is Stargate's loudness, counts these, and D0 asks for the other processor when a
; count of sixteen is over.

        cpu cop400
        org 0
start:  clra
        lei 1                   ; SK holds what XAS puts there
        lbi 0,14
        stii 0
round:  sc
        xas
        jsr pause
        rc
        xas
        jsr pause
        lbi 0,14                ; the count
        ld 0
        aisc 1                  ; skips the next with a carry
        jmp quiet
        x 0
        omg
        lbi 0,14
        obd                     ; D0 low: it asks
        jmp round
quiet:  x 0
        omg
        lbi 0,15
        obd
        jmp round

pause:  lbi 0,15
        inl                     ; A has the order, and the memory the upper lines
longer: nop
        nop
        aisc 1
        jmp longer
        ret
