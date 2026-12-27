; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The NewBrain's COP420 in its test ROM. It goes round the sixteen rows of keys, each of which is also a character of the
; display: it opens the latch, which lights the character that is in the shift register and moves on to the next row, closes
; it, which holds the row's four keys, and gives the Z80 the row's number and its keys, for which it gets the next
; character's first half; then what it found out about itself, for the second half.
;
; The outputs, by the digit in B: 1 not back to the first row, 2 the cassette's signal, 4 the latch open.
; RAM: 0,0 the row; 1,x the keys; 2,x the character; 3,x what it knows of itself.
        cpu cop400
        org 0
        clra
        ogi 14
        rc                      ; no clock on SK
        lei 1                   ; SIO counts down with each fall of what the cassette hears, which is what it sends
        aisc 10
        xas
        lbi 0,1
        obd
        jsrp pause
        lbi 0,3                 ; five times up and down
        obd
        jsrp pause
        lbi 0,1
        obd
        jsrp pause
        lbi 0,3
        obd
        jsrp pause
        lbi 0,1
        obd
        jsrp pause
        lbi 0,3
        obd
        jsrp pause
        lbi 0,1
        obd
        jsrp pause
        lbi 0,3
        obd
        jsrp pause
        lbi 0,1
        obd
        jsrp pause
        lbi 0,3
        obd
        jsrp pause
        lbi 0,1
        obd
        jsrp pause
        clra
        xas                     ; 5 are left
        lbi 3,2
        x 0
        lbi 3,1
        stii 10
        lei 8                   ; from now on it shifts out
        lbi 0,0
        stii 0
        jmp row

; ---- called from everywhere ----
        org $80
pause:  nop
        nop
        nop
        nop
        nop
        nop
        nop
        nop
        nop
        nop
        ret
; A and RAM to the Z80, and its answer to A, the lower half, and RAM
swap:   camq
        ogi 15
.wait:  skgbz 0                 ; until it has written
        jp .wait
        cqma
        ret

        org $100
row:    lbi 0,0
        clra
        ske
        jp .other
        lbi 0,4                 ; the first row
        jp .open
.other: lbi 0,5
.open:  obd
        jsrp pause
        jsrp pause
        lbi 0,1
        obd
        jsrp pause
        ing                     ; three keys here, and one on the other port
        lbi 1,0
        x 0
        inin
        lbi 1,1
        x 0
        clra
        lbi 1,0
        skmbz 2
        aisc 1
        skmbz 1
        aisc 2
        skmbz 3
        aisc 8
        lbi 1,1
        skmbz 0
        aisc 4
        lbi 1,2
        x 0
        ldd 0,0
        jsrp swap
        lbi 2,1
        x 0
        lbi 1,2
        ld 0
        lbi 2,0
        x 0
        jmp more
        org $140
more:   ldd 3,2                 ; in a place of its own, as the answer comes there
        lbi 3,0
        x 0
        ldd 3,1
        jsrp swap
        lbi 2,3
        x 0
        lbi 3,0
        ld 0
        lbi 2,2
        x 0
        sc                      ; the character's sixteen strokes, four in four cycles
        ldd 2,0
        xas
        ldd 2,1
        nop
        xas
        ldd 2,2
        nop
        xas
        ldd 2,3
        nop
        xas
        rc
        nop
        nop
        xas
        lbi 0,0
        clra
        aisc 1
        add
        x 0
        jmp row
