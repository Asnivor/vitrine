; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Radio-99DM: latches where the Micro-80 has its PPI, and a speaker.
        cpu z80
KEY_A   equ 7
KEY_B   equ 6
KEY_C   equ 5
KEY_CONTROL equ 4
SPEAKER equ 4
LOUD    equ 2
PICTURE_FIRST equ $E0
SYSTEM_FIRST equ $F0
        include "text.asm"

title:  db "VITRINE TEST ROM - RADIO-99DM",0

extra:  ret
