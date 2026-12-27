; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The characters of both terminals, eight bytes each: our letters at 32 to 95, their opposites 128 further up, the line under
; a character at 95 too (its first rows are what shows there), nothing at 0 and patterns everywhere else.

        cpu 8080
        org 0
        ds 8,0
        ds 248,$54
        font 8
        ds 256,$2A
        ds 256,$7C
        font 8, inverse
        ds 256,$10
