; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The character generator: two sets of 128, six dots wide and low where they are lit. Our letters are at 32 to 95 of each,
; between signs that differ from set to set.
        cpu z80
        org 0
        ds 128,$D5
        ds 128,$C7
        font 8, narrow, inverse
        ds 128,$F8
        ds 128,$CC
        ds 128,$EA
        ds 128,$F8
        font 8, narrow, inverse
        ds 128,$C7
        ds 128,$D2
