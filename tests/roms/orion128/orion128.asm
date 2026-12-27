; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Orion-128, with its 8080 or the Z80 Card II: 2K in the place of the monitor.
        cpu z80
RAM_FIRST equ 0
PAGER   equ $FB00               ; the Z80 Card's: which 16K are at 0, and bit 6 lets the frame's interrupt through
        org $F800
        jp start                ; the ROM is everywhere until the first read from here
start:
        include "text.asm"

title:  db "VITRINE TEST ROM - ORION-128",0

; A Z80 shows by its parity flag, which is an overflow after a sum. The rest is the card's alone.
extra:  call say
        db 0,6,"PROCESSOR: ",0
        ld a,$7F
        inc a
        ld hl,t_8080
        jp po,print
        ld hl,t_z80
        call print
        call say
        db 0,7,"PAGER ",0
        ld hl,$8000             ; the third 16K at 0
        ld (hl),$A5
        ld a,2
        ld (PAGER),a
        ld a,(0)
        ld d,a
        xor a
        ld (PAGER),a
        ld (hl),a
        ld a,d
        cp $A5
        call verdict
        call say
        db 0,8,"INTERRUPTS: ",0
        ld a,$C3
        ld ($0038),a
        ld hl,tick
        ld ($0039),hl
        xor a
        ld (COUNT),a
        ld a,$80
        ld (PLACE),a            ; sixty columns meanwhile
        ld a,$40
        ld (PAGER),a
        im 1
        ei
        ld a,30
        call pause
        di
        ld (PAGER),a
        ld (PLACE),a
        ld a,(COUNT)
        jp hex

tick:   push af
        ld a,(COUNT)
        inc a
        ld (COUNT),a
        pop af
        ei
        ret
t_8080: db "8080",0
t_z80:  db "Z80",0
