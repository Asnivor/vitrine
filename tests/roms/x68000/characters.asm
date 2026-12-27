; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; Stands in for the X68000's 768K of characters: these 8K, over and over, have our letters where the machine keeps the ones
; of 8 by 8 (at $F3A000) and of 8 by 16 dots (at $F3A800).
        cpu 68000
        org 0
        ds 256,0
        font 8
        ds $800-$,0
        ds 512,0
        font 16, tall
