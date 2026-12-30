; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The Intellivision's graphics ROM for its test: our letters, by their ASCII number less 32, and nothing else.
        cpu z80
        org 0
        font 8
        ds $800-$,0
