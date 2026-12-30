; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Micro-80.
        cpu z80
KEY_A   equ 7
KEY_B   equ 6
KEY_C   equ 5
KEY_CONTROL equ 4
SPEAKER equ 1
LOUD    equ 1
PICTURE_FIRST equ $E0
SYSTEM_FIRST equ $F0
        include "text.asm"

title:  db "VITRINE TEST ROM - MICRO-80",0

extra:        include "quasi_disk.asm"
