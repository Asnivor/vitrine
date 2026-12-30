; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The same for the game that SK switches off: SK stays high for as long as the number is 8 or more.

        include "lines.inc"

        org $1A0
lower:  lbi 0,0
        skmbz 3
        jmp keep
        rc
        jmp keep

last:   ret
