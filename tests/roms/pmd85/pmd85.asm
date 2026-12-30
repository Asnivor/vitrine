; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the PMD 85-1, 85-2 and 85-2A and the two Didaktik Alfas: 4K, at $8000 and, after a reset, at 0.
; What follows it is the ROM module, and the Alfas' own BASIC.
        cpu z80
BASE    equ $8000
RAM_END equ $80                 ; above are this ROM and the picture
PICTURE_END equ 0
UPPER   equ $90                 ; where the 85-2A has RAM under its ROM
UPPER_END equ $C0
        org BASE
        include "main.asm"
        include "sockets.asm"

        align $1000
        include "module.asm"
