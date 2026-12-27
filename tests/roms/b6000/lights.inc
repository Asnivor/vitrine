; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Lights the strobes one after another, each with a digit of its own until a button is pressed: the buttons on KB, and
; those on DIN with weights of their own, move the digits on. The loudspeaker is driven for half of each strobe's time.
; The RAM's file 0 has the strobe at 0, the digit at 7 and what is left of the time at 8. An instruction after `adx`,
; `tdin` or `read` that must run either way has a NOP before it, which can be skipped.

start:  lb 0,0
        lda 0
        atbz                ; the segments are off, and this strobe is on
        lb 0,7
        lda 0
        read
        nop
        adx 3
        nop
        tdin 1
        adx 1
        nop
        tdin 2
        adx 2
        nop
        tdin 3
        adx 4
        nop
        exc 0,0
        sc
        tkbs                ; the digit, and on the B6000 the loudspeaker
first:  lb 0,8
.wait:  lda 0
        adx 1               ; skips when there is no carry
        tra .done
        exc 0,0
        tra .wait
        nop
.done:  nop
        exc 0,0             ; nought again
        rsc
        lb 0,7
        tkbs
        lb 0,8
.rest:  lda 0
        adx 1
        tra .over
        exc 0,0
        tra .rest
        nop
.over:  nop
        exc 0,0
        lb 0,0
        lda 0
        adx 1
        nop
        exc 0,0
        tra start
        nop
