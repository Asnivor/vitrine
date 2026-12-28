; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our program for Wildfire's S2150. It takes the strobes A0 to A12 low one after another, and with each shows a figure
; and then two digits as they are, which grow from round to round; so every light gets its turn, and A12 lets the sound
; through, whose pitch goes up with the number. What the buttons answer is in the second digit. The memory's file 0:
;   0: the number   1: what the buttons answered   2: the strobe

        cpu amis2000
        org 0
start:  lai 1
        eur                     ; D as it is
        lbz 0
        lai 0
        xci 0
        lai 0
        xci 0
        lai 0
        xc 0
round:  lbz 0
        lam 0
        ldf
        ljmp grid

        org $40
grid:   lbz 0                   ; every strobe high, but this one
        lai 15
        xab
        psh
        lai 2
        xab
        lam 0
        xab
        psl
        mvs
        lbz 0
        lam 0
        rsc
        disn
        jms wait
        stc
        disn
        jms wait
        ljmp keys

        org $600
keys:   lbz 0                   ; a bit for each button that is down
        lai 1
        xab
        lai 0
        xc 0
        lai 1
        szi
        jmp two
        stm 0
two:    lai 2
        szi
        jmp three
        stm 1
three:  lai 4
        szi
        jmp shown
        stm 2
shown:  lbz 0
        lam 0
        xae
        lai 1
        xab
        lae
        disb
        jms wait2
        ljmp next

        org $640
next:   lbz 0
        lai 2
        xab
        lam 0
        adis 4                  ; skips the next without a carry: 13 strobes
        jmp over
        adis 13                 ; three less
        nop
        xc 0
        ljmp grid
over:   lai 0
        xc 0
        lbz 0
        lam 0
        adis 1
        nop
        xc 0
        ljmp round

        org $3C0
wait:   lai 0
more:   lbz 3
        xc 0
        lam 0
        xc 0
        adis 1
        jmp done
        jmp more
done:   rt

        org $7C0                ; a call from the second half reaches the page 15 of that
wait2:  lai 0
more2:  lbz 3
        xc 0
        lam 0
        xc 0
        adis 1
        jmp done2
        jmp more2
done2:  rt
