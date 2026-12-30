; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Radio-86RK with 32K or 16K: 2K at F800, and at 0 until the first read from the top.
        cpu z80
CRT     equ $C000
DMA     equ $E000
KEY_OUT equ $8000
KEY_IN  equ $8000+1
KEY_C   equ $8000+2
KEY_CONTROL equ $8000+3
KEY_MODE equ $8A
PARAMETER4 equ $D3
NORMAL  equ $80
RAM_FIRST equ 0
RAM_END equ $80
        org $F800
        jp start
start:
        include "text.asm"

title:  db "VITRINE TEST ROM - RADIO-86RK",0

extra:  ret
