; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The Nascom's screen, at SCREEN, and its keyboard, for z80_report.asm.
; The first row is the last in the RAM; the others begin 10 bytes into theirs
putscr: push hl
        push de
        push bc
        ld hl,(CURSOR)
        cp 13
        jr z,.new
        ld c,a
        ld a,h
        dec a
        and 15
        ld d,a
        ld e,0                  ; 64 each
        srl d
        rr e
        srl d
        rr e
        ld a,l
        add a,10
        add a,e
        ld e,a
        ld a,d
        add a,SCREEN>>8
        ld d,a
        ld a,c
        ld (de),a
        inc l
        ld a,l
        cp 48
        jr nz,.done
.new:   ld l,0
        inc h
.done:  ld (CURSOR),hl
        pop bc
        pop de
        pop hl
        ret

read_line:                      ; back to the first row, then on
        ld a,2
        out (KEYBOARD),a
        xor a
        out (KEYBOARD),a
        push bc
        inc c
.next:  dec c
        jr z,.there
        inc a
        out (KEYBOARD),a
        xor a
        out (KEYBOARD),a
        jr .next
.there: in a,(KEYBOARD)
        cpl
        pop bc
        ret

at_line:                        ; four to a row
        push hl
        ld hl,14<<8
        ld a,c
        cp KEYLINES
        jr z,.there
        dec h
        and 4
        jr nz,.second
        dec h
.second:
        ld a,c
        and 3
        jr z,.there
        ld b,a
        xor a
.ten:   add a,10
        djnz .ten
        ld l,a
.there: ld (CURSOR),hl
        pop hl
        ret
