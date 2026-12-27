; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The character generator: two sets of 128, five dots wide in the bits 0 to 4. Our letters are at 32 to 95 of each. The
; signs round them are patterns: the second set's are the first's the other way.
        cpu z80
        org 0
        ds 128,$2A
        ds 128,$38
        font 8, narrow
        ds 128,$07
        ds 128,$33
        ds 128,$15
        ds 128,$07
        font 8, narrow
        ds 128,$38
        ds 128,$0C
