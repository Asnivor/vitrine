; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; `putscr` and `at_line` of z80_report.asm for a Z80 machine whose picture is dots, eight to a byte, line by line in the
; memory that the processor sees: letters of 8 by 8. The ROM has DOTS, where the picture begins; PITCH, a line's bytes; COLUMNS
; and ROWS; LINECOL, where at_line's columns begin; `letters`, the font; and CURSOR, two bytes: the column and the row.
putscr: push af
        push bc
        push de
        push hl
        cp 13
        jr z,.newline
        sub 32
        ld l,a
        ld h,0
        add hl,hl
        add hl,hl
        add hl,hl
        ld de,letters
        add hl,de
        push hl
        ld hl,DOTS
        ld de,PITCH*8
        ld a,(CURSOR+1)
        or a
        jr z,.top
        ld b,a
.row:   add hl,de
        djnz .row
.top:   ld a,(CURSOR)
        ld e,a
        ld d,0
        add hl,de
        pop de
        ld b,8
.line:  ld a,(de)
        ld (hl),a
        inc de
        push de
        ld de,PITCH
        add hl,de
        pop de
        djnz .line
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
        pop de
        pop bc
        pop af
        ret
