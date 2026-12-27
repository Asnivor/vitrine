; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the MATO, which has none of the family's sockets: its keyboard, its speaker and its tape
; share the motherboard's 8255. 16K at $8000 and, after a reset, at 0.
;   line 28     the seven columns of the keyboard, and the keys that have a line of port C
        cpu z80
BASE    equ $8000
RAM_END equ $80
PICTURE_END equ 0
UPPER   equ $90                 ; nothing but ROM
UPPER_END equ $C0
        org BASE
        include "main.asm"

title:  db "VITRINE TEST ROM - MATO",0
ROWS    equ 8
extra:  ld a,$8A                ; port C's upper half reads the keys Stop, Shift and Control, and the tape
        out (BOARD+3),a
        call say
        db 0,6,"SPEAKER AND TAPE OUT",0
        ld c,1                  ; bit 0 is the tape's, bit 1 the speaker's
        ld b,60
        call square
        ld c,2
        ld b,120
        call square
        ld b,60

; B * 256 half periods of C's lines
square: ld d,0
.next:  ld a,(SOUND)
        xor c
        ld (SOUND),a
        out (BOARD+2),a
        ld a,b
.wait:  dec a
        jp nz,.wait
        dec d
        jp nz,.next
        ret

look:   ld c,$FE
.column: ld a,c
        out (BOARD),a
        in a,(BOARD+1)
        ld (hl),a
        inc hl
        ld a,c
        rlca
        ld c,a
        cp $7F
        jp nz,.column
        in a,(BOARD+2)
        ld (hl),a
        inc hl
        ret
