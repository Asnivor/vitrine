; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The Partner's character generator: eight sets of 128, six dots wide and low where they are lit. Our letters are at 32 to 95
; of each, between signs that differ from set to set.
        cpu z80
        org 0
        ds 128,$C0
        ds 128,$FF
        font 8, narrow, inverse
        ds 128,$C8
        ds 128,$D0
        ds 128,$C7
        ds 128,$FC
        font 8, narrow, inverse
        ds 128,$CD
        ds 128,$D1
        ds 128,$CE
        ds 128,$F9
        font 8, narrow, inverse
        ds 128,$D2
        ds 128,$D2
        ds 128,$D5
        ds 128,$F6
        font 8, narrow, inverse
        ds 128,$D7
        ds 128,$D3
        ds 128,$DC
        ds 128,$F3
        font 8, narrow, inverse
        ds 128,$DC
        ds 128,$D4
        ds 128,$E3
        ds 128,$F0
        font 8, narrow, inverse
        ds 128,$E1
        ds 128,$D5
        ds 128,$EA
        ds 128,$ED
        font 8, narrow, inverse
        ds 128,$E6
        ds 128,$D6
        ds 128,$F1
        ds 128,$EA
        font 8, narrow, inverse
        ds 128,$EB
        ds 128,$D7
