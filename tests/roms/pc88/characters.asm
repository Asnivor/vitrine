; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The characters of the PC-8001s and PC-8801s: 256 of eight lines. They go into the kanji's ROM as well, which holds them in the
; mkII and later.
        org 0
        ds $100,$24
        font 8
        ds $500-$,$66
        font 8, inverse
        ds $800-$,$0F
