; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; The font ROM: 1K for the kanji, each two of our letters one over the other, which the machine has over and over; then the
; 8-dot characters, 8 lines high and 16 lines high.
        cpu 8086
        org 0
        font 16, tall
        ds $100,0
        font 8
        ds $C00-$,0
        ds $200,0
        font 16, tall
        ds $1C00-$,0
