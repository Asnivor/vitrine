; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Four ROMs in the place of BASIC's, each with a letter that poly1.asm shows.

        cpu 6809
        org $C000
        db "A"
        org $D000
        db "B"
        org $E000
        db "C"
        org $F000
        db "D"
