; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The interrupt of a CDP1861 or CDP1864, whose picture is what the CDP1802's DMA gives it: eight bytes a line from the page
; BASE on, and each eight four times. Put `picture` in R1 and the stack's end in R2, and let the chip begin with INP 1. R0 is
; the DMA's, and R8 counts the pictures. It has to lie on one page. It is 29 cycles from the interrupt to the first line, and
; then three instructions to a line.

picture_end:
        lda r2
        ret
picture: dec r2
        sav
        dec r2
        str r2
        inc r8
        sex r2
        sex r2
        sex r2
        ldi BASE
        phi r0
        ldi 0
        plo r0
.row:   glo r0
        sex r2
        sex r2                  ; (the first line has gone)
        dec r0
        plo r0
        sex r2
        dec r0
        plo r0
        sex r2
        dec r0
        plo r0
        bn1 .row
        glo r0                  ; the last four lines, which the flag marks
        sex r2
        sex r2
        dec r0
        plo r0
        sex r2
        dec r0
        plo r0
        sex r2
        dec r0
        plo r0
        br picture_end
