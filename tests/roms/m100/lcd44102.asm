; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The display of ten HD44102s, five across and two down, each with 50 columns of four bytes; and the uPD1990A, whose pins are
; port A's, like the choice of a display's chip.

LCD     equ $F0                 ; its commands, and then its data
MASK    equ SPARE
CHIP    equ SPARE+1
COLUMN  equ SPARE+2
LETTER  equ SPARE+3

screen_on:
        ld a,$FF                ; all ten at once
        out (CHOICE),a
        ld a,QUIET+3
        out (CONTROL),a
        ld a,$3B                ; upwards, on, and from the first line
        out (LCD),a
        ld a,$39
        out (LCD),a
        ld a,$3E
        out (LCD),a
        xor a
.page:  out (LCD),a
        ld b,a
        ld c,50
        xor a
.clear: out (LCD+1),a
        dec c
        jp nz,.clear
        ld a,b
        add a,$40
        jp nc,.page
        ret

; HL's letter on row B, column C: six columns, whose lowest bits are the top ones
show:   ld (LETTER),hl
        ld a,b                  ; the chip of the row's first, and the page in it
        and 4
        jp z,.upper
        ld a,5
.upper: ld d,a
        ld a,b
        and 3
        rrca
        rrca
        ld e,a
        ld a,c
        add a,a
        add a,c
        add a,a
.chip:  cp 50
        jp c,.found
        sub 50
        inc d
        jp .chip
.found: or e
        ld (COLUMN),a
        ld a,d
        ld (CHIP),a
        ld a,$80
        ld (MASK),a
.next:  ld a,(CHIP)             ; the chip's bit of the ten
        ld hl,1
.shift: dec a
        jp m,.chosen
        add hl,hl
        jp .shift
.chosen: ld a,l
        out (CHOICE),a
        ld a,(LINES)
        and $FC
        or h
        out (CONTROL),a
        ld a,(COLUMN)
        out (LCD),a
        ld hl,(LETTER)
        ld a,(MASK)
        ld b,a
        ld c,8
        ld d,0
.dot:   ld a,(hl)
        inc hl
        and b
        add a,$FF
        ld a,d
        rra
        ld d,a
        dec c
        jp nz,.dot
        out (LCD+1),a
        ld hl,COLUMN
        inc (hl)
        ld a,(hl)
        and $3F
        cp 50
        jp nz,.same
        ld a,(hl)
        sub 50
        ld (hl),a
        ld hl,CHIP
        inc (hl)
.same:  ld a,b
        rrca
        ld (MASK),a
        cp $02
        jp nz,.next
        ret

; The clock's forty bits, the seconds first
read_clock:
        ld a,3
        call strobe
        ld a,1
        call strobe
        ld c,5
.byte:  ld b,8
.bit:   in a,(INPUTS)
        rra
        ld a,d
        rra
        ld d,a
        ld a,$09
        out (CHOICE),a
        ld a,$01
        out (CHOICE),a
        dec b
        jp nz,.bit
        ld a,d
        call hex
        ld a,1                  ; (which the letters have changed)
        out (CHOICE),a
        dec c
        jp nz,.byte
        ret

letters: ds 256,0
        font 8
