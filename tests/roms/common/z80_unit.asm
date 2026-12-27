; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; NEC's PC-80S31 disk unit from a Z80 machine: with pc80s31.asm as its ROM, it is sent bytes over the two 8255s and must send
; the right ones back, with the handshake's lines. The ROM has UNIT, the first port of the four, and z80_report.asm.
;   unit_test  says whether it did
unit_test:
        ld a,$91                ; A in, B out, C half and half
        out (UNIT+3),a
        ld e,0
        ld bc,$6996             ; what is sent, and what should come
        call .ask
        ld bc,$CB34
        call .ask
        ld bc,$0147             ; its memory
        call .ask
        ld bc,$0280             ; its disk controller, asked for what it doesn't know
        call .ask
        ld a,e
        or a
        jp verdict
.ask:   ld a,b
        out (UNIT+1),a
        ld a,c
        out (UNIT+2),a
        ld hl,0
.wait:  in a,(UNIT)
        cp c
        jr z,.lines
        dec hl
        ld a,h
        or l
        jr nz,.wait
        inc e
.lines: ld hl,2000              ; ours come back in the lower half
        ld a,c
        rrca
        rrca
        rrca
        rrca
        and $0F
        ld d,a
.line:  in a,(UNIT+2)
        and $0F
        cp d
        ret z
        dec hl
        ld a,h
        or l
        jr nz,.line
        inc e
        ret
