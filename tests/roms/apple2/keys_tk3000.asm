; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; In the place of the program of the TK3000's keyboard, a Z80. Each key sends 8 times its bit and its line; Control, Shift and
; Caps Lock 88 to 90. The chip's address lines aren't in order but for the lowest seven, so it is all in 128 bytes.
        cpu z80
        org 0
        di
        ld sp,$2400
        ld bc,$8700             ; the English characters
        out (c),a
scan:   ld hl,$2000             ; what was held before
        ld de,$8001             ; the bit it reads
.bit:   ld b,d
        ld c,e
        in a,(c)
        call row
        inc l
        sla e
        rl d
        set 7,d
        ld a,d
        cp $88
        jr nz,.bit
        ld bc,0                 ; the keys wired apart
        in a,(c)
        cpl
        and 7
        call row
        jr scan
; sends the keys in A that have gone down since the last time
row:    ld b,(hl)
        ld (hl),a
        ld c,a
        ld a,b
        cpl
        and c
        ld b,a
        ld a,l
        add a,a
        add a,a
        add a,a
        ld c,a
        ld a,b
        ld b,8
.key:   rrca
        jr nc,.up
        push bc
        ld b,$81                ; the code, and the strobe's rise
        out (c),a
        ld b,$80
        out (c),a
        pop bc
.up:    inc c
        djnz .key
        ret
