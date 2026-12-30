; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The P2000M's characters for its test ROM: 224 from the space on, ten lines each, the leftmost of the six dots in bit 5.
; After our 64 letters come stripes, and then the letters inverted.
        cpu z80
        org $0000
        font 10, narrow
        ds 16*10,$2A
        ds 16*10,$33
        font 10, narrow, inverse
        ds 32*10,$0F
        ds 32*10,$38
