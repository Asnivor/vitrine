; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The upper half of the test ROM's 16K, and the extension ROM: the characters. tvc.asm has the program.
        cpu z80
        org $2000
        db "VITRINE'S OWN"
        org $2000+32*8
        font 8
        org $3FFF
        db 0
