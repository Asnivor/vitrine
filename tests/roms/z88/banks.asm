; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The last four banks of the Z88's test ROM: each 8K ends with its number.
        cpu z80
        org $0000
        ds $1FFF,0
        db 8
        ds $1FFF,0
        db 9
        ds $1FFF,0
        db 10
        ds $1FFF,0
        db 11
        ds $1FFF,0
        db 12
        ds $1FFF,0
        db 13
        ds $1FFF,0
        db 14
        ds $1FFF,0
        db 15
