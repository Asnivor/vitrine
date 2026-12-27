; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own ROM for the SP0256 speech chip, in place of the SP0256-AL2: 2K at 1000 in its memory. A sound's number is a place
; two bytes further on, with a jump of twelve bits: the page's four backwards, then the opcode, then the other eight backwards.
; Sound 0 is a pause; the others are "ah", "ee" and "sss" over and over.
        cpu z80
        org $1000
        db $E0,$09, $E0,$05, $E0,$03, $E0,$07
        db $E0,$05, $E0,$05, $E0,$03, $E0,$07
        db $E0,$05, $E0,$05, $E0,$03, $E0,$07
        db $E0,$05, $E0,$05, $E0,$03, $E0,$07
        db $E0,$05, $E0,$05, $E0,$03, $E0,$07
        db $E0,$05, $E0,$05, $E0,$03, $E0,$07
        db $E0,$05, $E0,$05, $E0,$03, $E0,$07
        db $E0,$05, $E0,$05, $E0,$03, $E0,$07
        db $E0,$05, $E0,$05, $E0,$03, $E0,$07
        db $E0,$05, $E0,$05, $E0,$03, $E0,$07
        db $E0,$05, $E0,$05, $E0,$03, $E0,$07
        db $E0,$05, $E0,$05, $E0,$03, $E0,$07
        db $E0,$05, $E0,$05, $E0,$03, $E0,$07
        db $E0,$05, $E0,$05, $E0,$03, $E0,$07
        db $E0,$05, $E0,$05, $E0,$03, $E0,$07
        db $E0,$05, $E0,$05, $E0,$03, $E0,$07
        ds $1090-$,$00
        db $F8,$00              ; a pause of eight, and the end
        ds $10A0-$,$00
; opcode 8: how often, then the loudness, the period, and the filter's six pairs
        db $8F,$74,70, $58,$B3,$53,$CB,$42,$FF,0,0,0,0,0,0, $00
        ds $10C0-$,$00
        db $8F,$74,62, $5C,$9D,$53,$F7,$49,$12,0,0,0,0,0,0, $00
        ds $10E0-$,$00
        db $8F,$74,0, $2D,$2E,$24,$36,0,0,0,0,0,0,0,0, $00
        ds $1800-$,$00
