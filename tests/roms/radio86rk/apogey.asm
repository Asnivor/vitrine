; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Apogey BK-01: 4K at F000, of which the second half is at 0 until the first read from the top.
        cpu z80
CRT     equ $EF00
DMA     equ $F000
TIMER   equ $EC00
KEY_OUT equ $ED00
KEY_IN  equ $ED00+1
KEY_C   equ $ED00+2
KEY_CONTROL equ $ED00+3
KEY_MODE equ $8A
PARAMETER4 equ $D3
NORMAL  equ $80
RAM_FIRST equ 0
RAM_END equ $EC
        org $F000
        ds $0800,$FF
        jp start
start:
        include "text.asm"

title:  db "VITRINE TEST ROM - APOGEY BK-01",0

; A, C sharp and E, one after the other and then together; the second character set while they sound
extra:  call say
        db 1,5,"TIMER ",0
        ei
        ld hl,TIMER+3
        ld (hl),$36
        ld (hl),$76
        ld (hl),$B6
        ld hl,TIMER
        ld (hl),lo(4040)
        ld (hl),hi(4040)
        call pause
        inc hl
        ld (hl),lo(3207)
        ld (hl),hi(3207)
        call pause
        inc hl
        ld (hl),lo(2697)
        ld (hl),hi(2697)
        call pause
        ld a,0
        ld (TIMER+3),a
        ld hl,TIMER
        ld d,(hl)
        ld e,(hl)
        call pause
        ld (TIMER+3),a
        ld b,(hl)
        ld c,(hl)
        ld hl,TIMER+3           ; mode 0 without a count: silence
        ld (hl),$30
        ld (hl),$70
        ld (hl),$B0
        di
        ld a,b
        cp d
        jp nz,.counts
        ld a,c
        cp e
        jp nz,.counts
        or 1
        jp verdict
.counts: xor a
        jp verdict

; A is 0 after it
pause:  ld bc,$4000
.wait:  dec bc
        ld a,b
        or c
        jp nz,.wait
        ret
