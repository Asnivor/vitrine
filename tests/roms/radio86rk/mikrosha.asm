; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Mikrosha.
        cpu z80
CRT     equ $D000
DMA     equ $F800
TIMER   equ $D800
USER    equ $C800               ; the second PPI, whose port B has the character set in bit 7
KEY_IN  equ $C000
KEY_OUT equ $C001
KEY_C   equ $C002
KEY_CONTROL equ $C003
KEY_MODE equ $98
PARAMETER4 equ $D3
NORMAL  equ $80
RAM_FIRST equ 0
RAM_END equ $80
        org $F800
        jp start
start:
        include "text.asm"

title:  db "VITRINE TEST ROM - MIKROSHA",0

; the timer's third channel sounds while port C lets it count (bit 2) and lets it out (bit 1)
extra:  call say
        db 1,5,"TIMER ",0
        ld a,$B6
        ld (TIMER+3),a
        ld hl,TIMER+2
        ld (hl),lo(4040)
        ld (hl),hi(4040)
        ld a,6
        ld (KEY_C),a
        call pause
        ld a,$80
        ld (TIMER+3),a
        ld d,(hl)
        ld e,(hl)
        ld a,4                  ; it counts and isn't heard
        ld (KEY_C),a
        call pause
        ld a,$80
        ld (TIMER+3),a
        ld b,(hl)
        ld c,(hl)
        xor a                   ; it doesn't count
        ld (KEY_C),a
        ld a,b
        cp d
        jp nz,.counts
        ld a,c
        sub e
        jp z,.stuck
.counts: xor a
        jp .shown
.stuck: or 1
.shown: call verdict
        call say
        db 1,6,"THE OTHER CHARACTERS FOR A MOMENT",0
        ld a,$80
        ld (USER+3),a
        ld (USER+1),a
        call pause
        xor a
        ld (USER+1),a
        ret

pause:  ld bc,$4000
.wait:  dec bc
        ld a,b
        or c
        jp nz,.wait
        ret
