; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The characters of the Pasopia, the first half, and of the Pasopia 7, which has them reversed in the other.
        org 0
        db $FF,$81,$81,$81,$81,$81,$81,$FF
        ds $100-$,$18
        font 8
        ds $800-$,$42
        db $00,$7E,$7E,$7E,$7E,$7E,$7E,$00
        ds $900-$,$E7
        font 8, inverse
        ds $1000-$,$BD
