; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Drives the lines from R0 up to LINES - 1 one after another, each with a number on the outputs O that grows from round to round, so
; that every light and the loudspeaker get their turn. What the buttons on a line answer is added to its number.
; File 1 of the RAM has the numbers, file 2 what is left of each line's time.

start:  tcy 0
line:   setr
        ldx 1
        tka
        amaac               ; the number and the buttons
        ynea                ; the status latch, for the outputs' fifth input
        tdo
        ldx 2
wait:   imac
        br done             ; on a carry
        tam
        br wait
done:   tam                 ; nought again
        rstr
        ldx 1
        imac
        br next             ; whether there is a carry or not
next:   tam
        iyc
        ynec LINES
        br line
        br start
