; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; What stands in the place of BASIC and of the printer's ROM in the Basic Master's test ROM: words at both ends of each,
; which the program prints.
        cpu 6800
        org $B000
        db "BASIC ROM STARTS",0
        org $DFF0
        db "  AND ENDS",0
        org $E000
        db "PRINTER ROM STARTS",0
        org $E7F0
        db "  AND ENDS",0
