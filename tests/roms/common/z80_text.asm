; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; `putscr` of z80_report.asm for a Z80 machine whose screen is characters in memory. The ROM has SCREEN, where they begin; PITCH,
; from one row to the next; COLUMNS and ROWS; `cell`, which puts the character A at HL, its attributes too, and keeps
; everything but A; and CURSOR, two bytes: the column and the row. After the last row comes the first. A isn't kept.
putscr: push hl
        cp 13
        jr z,.newline
        push af
        push de
        ld hl,SCREEN
        ld de,PITCH
        ld a,(CURSOR+1)
.row:   or a
        jr z,.found
        add hl,de
        dec a
        jr .row
.found: ld a,(CURSOR)
        ld e,a
        ld d,0
        add hl,de
        pop de
        pop af
        call cell
        ld hl,CURSOR
        inc (hl)
        ld a,(hl)
        cp COLUMNS
        jr c,.done
.newline:
        ld hl,CURSOR
        ld (hl),0
        inc hl
        inc (hl)
        ld a,(hl)
        cp ROWS
        jr c,.done
        ld (hl),0
.done:  pop hl
        ret
