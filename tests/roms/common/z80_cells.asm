; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; A picture of characters in the RAM, for the test ROMs of Z80 machines (z80_print.asm prints with this `putc`).
; The ROM has: SCREEN, the first row; WIDTH, how far apart rows are; WRAP, how much of one is used; CELLS, how many bytes there are; CURSOR, a word, and
; COLUMN, a byte, in the RAM.
clear:  ld hl,SCREEN
        ld (CURSOR),hl
        ld de,SCREEN+1
        ld bc,CELLS-1
        ld (hl),' '
        ldir
        xor a
        ld (COLUMN),a
        ret

putc:   push hl
        push de
        ld hl,COLUMN
        cp 10
        jr z,.line
        ld de,(CURSOR)
        ld (de),a
        inc de
        ld (CURSOR),de
        inc (hl)
        ld a,(hl)
        cp WRAP
        jr nz,.done
.line:  ld a,WIDTH
        sub (hl)
        ld (hl),0
        ld hl,(CURSOR)
        ld e,a
        ld d,0
        add hl,de
        ld (CURSOR),hl
.done:  pop de
        pop hl
        ret
