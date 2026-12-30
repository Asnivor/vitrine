; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our program for the M58846 of Frogger and Jungler: grids on D0 to D11, plates on S, F, G and U, buttons on K. Each grid
; is lit twice, first with its number on F and G, which are the keys' strobes too. S has file 0 of the memory, what came
; in on K, and file 3, and then F has file 1 and G file 2:
;   file 1: 0 and 1 a sum with a carry, 2 the other pointer's work, 3 bits, 4 that the memory is good
;   file 2: 0 the rounds, whose lowest bit is on U too
;   file 3: 14 the first timer's interrupts, 15 what A was
; The second timer sounds all the time, a little higher in every round.

        cpu melps4
        org 0
start:  lxy 3,0                 ; a file, there and back
write:  tay
        xami 0
        b write
        lxy 3,15
read:   tay
        seam
        b bad
        dey
        b read
        lxy 1,4
        la 15
        xam 0
bad:    lxy 1,0                 ; 9 + 8
        la 9
        xam 0
        rc
        la 8
        amc
        xami 0
        nop
        la 0
        amc                     ; the carry, and what is there
        xam 0
        lcps 1
        lxy 1,2
        la 6
        xam 0
        lcps 0
        lxy 1,3
        sb 0
        sb 3
        rb 0
        szb 3
        sb 1
        la 0
        tba
        t2ab
        la 9
        tva
        ei

round:  lxy 0,0
grid:   sd
        tay
        ofa
        oga
        iak
        xam 3
        tam 3
        tba
        tam 0
        osab
        bm wait
        tam 1
        nop
        tam 3                   ; file 1
        ofa
        tam 2                   ; file 2, and back to 0
        oga
        bm wait
        rd
        iny
        sey 12
        b grid
        lxy 2,0
        tam 0
        add 1
        nop
        tba
        xam 0
        la 0
        t2ab
        su
        szb 0
        ru
        b round

        org $080                ; the interrupts
        rti
        nop
        lcps 1                  ; the first timer's
        lxy 3,15
        xam 0
        lxy 3,14
        tam 0
        add 1
        nop
        xam 0
        lxy 3,15
        tam 0
        lcps 0
        ei
        rti

        org $100
wait:   la 0
        b more

        org $180
more:   add 1                   ; skips the next without a carry
        b over
        b more
over:   rt
