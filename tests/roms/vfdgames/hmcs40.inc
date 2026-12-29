; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our program for the games on Hitachi's processors, whatever their wiring: it puts one of the pins D0 to D15 high after
; the other, which are the grids, the keys' strobes and the loudspeaker of each game, and shows its memory on the ports.
; The source is in the order that a page runs in; asm.py --scattered puts it where the chip looks for it.
;
; For the pin of number Y: R1 has file 0, what came in on R0; R2 has file 1, the pins INT0, INT1, D15 and D5; R3 has
; file 2: at 15 and 14 the timer's interrupts, at 13 those of the pins, at 12 that the memory is good, at 8 to 11
; results. R4 to R6 have constants, and D1 is high as well from the pin D8 on.
;
; START and TABLE are the first page and the one that the patterns are read from; PATTERNS is P's operand.

; ---- the timer's interrupt ----
        org $000
        xamr 15                 ; the pointers and A go away
        xspxy
        lxi 2
        lyi 15
        lam
        ai 1
        xma
        br carry
        br done
carry:  lyi 14
        lam
        ai 1
        xma
        br done
done:   xspxy
        xamr 15
        lti 0
        retf
        rtni

; ---- a pin's interrupt ----
        org $040
        xamr 15
        xspxy
        lxi 2
        lyi 13
        lam
        ai 1
        xma
        br more
more:   xspxy
        xamr 15
        reif0
        reif1
        rtni

; ---- the start: a file of the memory, there and back ----
        org START
        lxi 3
        lyi 0
write:  lay
        lmaiy
        br write
        lyi 15
read:   lay
        anem
        br bad
        dy
        br read
        lxi 2
        lyi 12
        lmiiy 15
bad:    lxi 2                   ; and some sums
        lyi 8
        sec
        lai 7                   ; 7 + 9 + 1, corrected for a decimal digit: 7, and a carry
        lmiiy 9
        lyi 8
        amc
        br over
over:   daa
        xma                     ; at 8
        lyi 9
        lmiiy 3
        lyi 9
        lai 5                   ; 3 - 5 with the carry: 14, and a borrow
        smc
        br none
none:   rotl                    ; with it 12
        xma                     ; at 9
        jmp table

        org TABLE
table:  lai 5
        lbi 1
        rec
        p PATTERNS              ; the word at $15 of the patterns
        lxi 2
        lyi 10
        lmaiy
        br next
next:   lab
        xma
        lti 0
        retf
        reif0
        reif1
        lbi 6                   ; and the ports that not every chip has
        lrb 4
        lbi 9
        lrb 5
        lbi 3
        lrb 6
        jmp scan

; ---- one pin after the other ----
        org $080
scan:   lyi 0
pin:    lxi 0
        lam
        lra 1
        lxi 1
        lam
        lra 2
        lxi 2
        lam
        lra 3
        ynei 8
        br plain
        sedd 1
plain:  sed
        jmp look
back:   lbi 15
wait:   decb                    ; DB
        br wait
        red
        iy
        br pin
        redd 1
        seie                    ; interrupts come here only: a test's status isn't kept for them
        nop
        nop
        reie
        br scan

        org $0C0
look:   lar 0
        lxi 0
        xma
        lxi 1
        rem 0
        ti0
        br yes0
        br no0
yes0:   sem 0
no0:    rem 1
        ti1
        br yes1
        br no1
yes1:   sem 1
no1:    jmp more_pins

        org $100
more_pins:
        lay                     ; D15 and D5, by the pointer Y; the pin that is high itself doesn't count
        lba
        rem 2
        ynei 15
        br other
        br no2
other:  lyi 15
        td
        br yes2
        lab
        lya
        br no2
yes2:   lab
        lya
        sem 2
no2:    rem 3
        ynei 5
        br fifth
        jmp back
fifth:  lyi 5
        td
        br yes3
        lab
        lya
        jmp back
yes3:   lab
        lya
        sem 3
        jmp back
