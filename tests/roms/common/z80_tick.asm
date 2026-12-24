; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; The interrupt's routine: longer than any of these machines holds the line.
tick:   push af
        push hl
        ld hl,TICKS
        inc (hl)
        ld hl,(TICKS)
        ld hl,(TICKS)
        pop hl
        pop af
        ei
        ret
