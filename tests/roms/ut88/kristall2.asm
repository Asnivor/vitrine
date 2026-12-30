; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Kristall-2: the PPI's ports the right way round.
        cpu z80
KEY_A   equ 0
KEY_B   equ 1
KEY_C   equ 2
KEY_CONTROL equ 3
SPEAKER equ 2
LOUD    equ $80
PICTURE_FIRST equ $E0
SYSTEM_FIRST equ $F0
        include "text.asm"

title:  db "VITRINE TEST ROM - KRISTALL-2",0

extra:  ret
