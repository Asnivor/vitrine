; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The Nascoms' characters, of 16 lines each; the Nascom 2's second ROM of them, the same turned over; and what the test looks
; for in the place of the BASIC.
        cpu z80
        org $0000
        ds 16*16,$55
        ds 16*16,$F0
        font 16, tall
        ds 32*16,$3C
        font 16, tall, inverse
        font 16, tall, inverse
        db "B"
        ds $1FFE,$FF
        db "C"
