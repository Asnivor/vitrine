; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; A keyboard's matrix, for the test ROMs of Z80 machines: writes each key's line and bit in hexadecimal as it goes down, and
; never returns. The ROM has: LINES, how many there are; HELD, a byte for each in the RAM; `readline`, which gives line C in
; A, low for a key that is down, and keeps BC; and z80_print.asm.
matrix: ld hl,HELD
        ld b,LINES
.clear: ld (hl),0
        inc hl
        djnz .clear
.scan:  ld c,0
.line:  call readline
        cpl
        ld e,a
        ld hl,HELD
        ld b,0
        add hl,bc
        ld a,(hl)
        cpl
        and e                   ; the new ones
        ld (hl),e
        ld b,8
.bit:   rrca
        jr nc,.up
        push af
        ld a,c
        rlca
        rlca
        rlca
        rlca
        add a,8
        sub b
        call hex
        pop af
.up:    djnz .bit
        inc c
        ld a,c
        cp LINES
        jr nz,.line
        jr .scan
