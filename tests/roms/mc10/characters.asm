; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Characters for the Alice 32's EF9345: four sets of 128, of which the first and the second are our letters, and the others
; stripes.

        cpu 6801
        org 0
        ds 512,0
        font 16, mirror, fours
        org $0800
        ds 512,0
        font 16, mirror, fours, inverse
        org $1000
        ds $0800,$0F
        ds $0800,$55
