; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; For test ROMs on an 8080, or on a Z80 as an 8080, whose picture has a page of 256 bytes for each eight dots across, from
; PICTURE on: what screen8080.asm needs.
;
; the character with the pattern at HL, at line D and column E
glyph:  ld a,e
        add a,hi(PICTURE)
        ld b,a
        ld a,d
        add a,a
        add a,a
        add a,a
        ld c,a
        ld d,8
.row:   ld a,(hl)
        ld (bc),a
        inc hl
        inc c
        dec d
        jp nz,.row
        ret
