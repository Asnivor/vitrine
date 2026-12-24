; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; For test ROMs whose picture is made of dots: text at a cursor, with a copy of its characters in RAM, 64 to a line, where
; the tests can find the words. For an 8080, or a Z80 as an 8080.
;   before  CURSOR, a word of RAM (column, line), and COPY, the copy's address, a multiple of 256
;   glyph   the program's own: draws the character with the pattern at HL at line D, column E; it may change every register
putc:   push af
        push bc
        push de
        push hl
        ld c,a
        ld hl,(CURSOR)
        ex de,hl                ; D = line, E = column
        ld a,d                  ; COPY + line * 64 + column
        rrca
        rrca
        ld l,a
        and 63
        add a,hi(COPY)
        ld h,a
        ld a,l
        and 192
        add a,e
        ld l,a
        ld (hl),c
        ld a,c
        sub font_first
        ld l,a
        ld h,0
        add hl,hl
        add hl,hl
        add hl,hl
        ld bc,font
        add hl,bc
        call glyph
        ld hl,(CURSOR)
        inc l
        ld (CURSOR),hl
        pop hl
        pop de
        pop bc
        pop af
        ret

; the copy starts with spaces
clear_copy:
        ld hl,COPY
.next:  ld (hl),' '
        inc hl
        ld a,h
        cp hi(COPY)+8
        jp nz,.next
        ret
