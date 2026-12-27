; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; The Mega II's characters: 256 of the first set, and the same again. Codes 20 to 5F are our letters in inverse, and A0 to DF
; as they are; the left dot is bit 0.
        cpu 6502
        org 0
        ds $100,0
        font 8, inverse, mirror
        ds $200,0
        font 8, mirror
        ds $800-$,0
        ds $100,0
        font 8, inverse, mirror
        ds $200,0
        font 8, mirror
        ds $1000-$,0
