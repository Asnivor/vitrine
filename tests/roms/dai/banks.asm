; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The four banks at &E000 of the DAI's test ROM: each its own number.
        cpu z80
        org $0000
        ds $1000,0
        ds $1000,1
        ds $1000,2
        ds $1000,3
