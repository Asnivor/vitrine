; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the PMD 85-3: 8K at $E000, and everywhere after a reset. What follows it is the ROM module.
        cpu z80
BASE    equ $E000
RAM_END equ $E0
PICTURE_END equ $E0             ; the rest of the picture is under this ROM
UPPER   equ $F0
UPPER_END equ 0
        org BASE
        include "main.asm"
        include "sockets.asm"

        align $2000
        include "module.asm"
