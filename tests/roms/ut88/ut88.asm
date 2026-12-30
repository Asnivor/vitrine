; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the UT-88 with its display module.
        cpu z80
KEY_A   equ 7
KEY_B   equ 6
KEY_C   equ 5
KEY_CONTROL equ 4
SPEAKER equ $A1
LOUD    equ 1
PICTURE_FIRST equ $E8
SYSTEM_FIRST equ $F4
        include "text.asm"

title:  db "VITRINE TEST ROM - UT-88",0

; whether the inversion bits have a memory of their own, and the clock's interrupt, if it is fitted, once a second
extra:  ld hl,CELLS+20*64
        ld (hl),1
        ld a,h
        sub 8
        ld h,a
        ld (hl),0
        ld a,(CELLS+20*64)
        or a
        ld hl,CELLS+20*64
        ld (hl),' '
        ld hl,t_one
        jp z,.shown
        ld hl,t_two
.shown: call say
        db 0,7,"INVERSION BITS: ",0
        call print
        ld a,$C3                ; RST 7 comes to 0038
        ld ($0038),a
        ld hl,tick
        ld ($0039),hl
        xor a
        ld (TICKS),a
        ei
        ld b,4                  ; about 3.5 seconds
.long:  ld de,0
.wait:  dec de
        ld a,d
        or e
        jp nz,.wait
        dec b
        jp nz,.long
        di
        call say
        db 0,8,"CLOCK INTERRUPTS: ",0
        ld a,(TICKS)
        call hex
        jp quasi_disk

tick:   push af
        ld a,(TICKS)
        inc a
        ld (TICKS),a
        pop af
        ei
        ret

t_one:  db "THE PICTURE'S",0
t_two:  db "THEIR OWN MEMORY",0
        include "quasi_disk.asm"
