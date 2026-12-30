; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The characters of the SV-806, sixteen lines each: our 64 letters from 32, and the same in inverse 128 further on.
        cpu z80
        org 0
        ds 512,$54
        font 16
        ds 512,$AA
        ds 512,$F0
        font 16, inverse
        ds 512,$0F
