; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The Tandy 200's display, an HD61830 with 240 by 128 dots, six to a byte; and its clock, an RP5C01.

LCD     equ $F0                 ; its data, and then the instruction's number

; the instruction A with the byte E
order:  out (LCD+1),a
        ld a,e
        out (LCD),a
        ret
screen_on:
        ld hl,.list
.next:  ld a,(hl)
        inc hl
        cp $FF
        jp z,.clear
        ld e,(hl)
        inc hl
        call order
        jp .next
.clear: ld a,12
        out (LCD+1),a
        ld hl,40*128
.byte:  xor a
        out (LCD),a
        dec hl
        ld a,h
        or l
        jp nz,.byte
        ret
.list:  db 0,$32, 1,$75, 2,39, 3,63, 8,0, 9,0, 10,0, 11,0, $FF

; HL's letter on row B, column C
show:   push hl
        ld hl,0
        ld de,320
.row:   dec b
        jp m,.found
        add hl,de
        jp .row
.found: ld b,0
        add hl,bc
        pop bc
        ld d,8
.line:  ld a,10
        ld e,l
        call order
        ld a,11
        ld e,h
        call order
        ld a,12
        out (LCD+1),a
        ld a,(bc)
        inc bc
        out (LCD),a
        ld a,l
        add a,40
        ld l,a
        ld a,h
        adc a,0
        ld h,a
        dec d
        jp nz,.line
        ret

; The clock's digits, which are its first thirteen registers
read_clock:
        in a,($90)
        call digit
        in a,($91)
        call digit
        in a,($92)
        call digit
        in a,($93)
        call digit
        in a,($94)
        call digit
        in a,($95)
        call digit
        in a,($96)
        call digit
        in a,($97)
        call digit
        in a,($98)
        call digit
        in a,($99)
digit:  and 15
        add a,'0'
        jp putc

letters: ds 256,0
        font 8, mirror
