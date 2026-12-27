; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The DAI's characters for its test ROM: sixteen lines each, the leftmost dot in bit 0. Patterns go before and after our
; letters.
        cpu z80
        org $0000
        ds 32*16,$AA
        font 16, mirror
        ds 32*16,$0F
        ds 32*16,$33
        font 16, mirror, inverse
        ds 32*16,$81
