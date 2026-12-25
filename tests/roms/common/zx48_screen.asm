; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Prints A on the Spectrum's screen and in the log.
putc:   push hl
        push de
        push bc
        push af
        ld hl,(LOGP)
        ld (hl),a
        inc hl
        ld (LOGP),hl
        cp 10
        jr z,.newline
        sub font_first
        ld l,a
        ld h,0
        add hl,hl
        add hl,hl
        add hl,hl
        ld de,font
        add hl,de
        ld a,(CURY)
        and $18
        or $40
        ld d,a
        ld a,(CURY)
        rrca
        rrca
        rrca
        and $E0
        ld e,a
        ld a,(CURX)
        or e
        ld e,a
        ld b,8
.row:   ld a,(hl)
        ld (de),a
        inc hl
        inc d
        djnz .row
        ld hl,CURX
        inc (hl)
        bit 5,(hl)
        jr z,.done
.newline:
        ld hl,CURX
        ld (hl),0
        inc hl
        inc (hl)
.done:  pop af
        pop bc
        pop de
        pop hl
        ret

        include "z80_print.asm"
        include "font.asm"
