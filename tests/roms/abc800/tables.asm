; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; The ABC 800s' small ROMs: the letters in the SAA5052's way at 0 and in the others' at &400, the PROMs, and the numbers of
; the machines.
        cpu z80
        org 0
        font 10, narrow
        org $400
        ds 32*16
        font 16, narrow
        org $C00
; HRU II: what colour each of four kinds of dot is
        db 0,1,2,4, 0,3,5,6, 0,7,1,2, 0,1,6,7
; The ABC 806's rows of characters: as they are, for each of its sizes
        org $C10
        db 0,1,2,3,4,5,6,7,8,9,14,14,14,14,14,14
; Its lines with dots: 240, from the 27th after the sync
        org $C20
        ds 27
        ds 240,1
        ds 245
        org $E20
        db 0,1,2,3
