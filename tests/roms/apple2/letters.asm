; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our letters (../common/font.asm) in the character ROMs' ways. Each starts 256 bytes into its part, so that @ comes first and
; space after _. The dots are the seven lowest bits.
        org $0000
; the II's: every code of 64 the same, the leftmost dot in bit 6
        font 8
        font 8
        font 8
        font 8
        font 8
; the IIe's and IIc's: the leftmost dot in bit 0, and a lit one clear. The inverse codes come first.
        font 8, mirror
        font 8, mirror
        font 8, inverse, mirror
        font 8, inverse, mirror
        font 8, inverse, mirror
; the Laser 128's: a lit one set. The French set comes first, with a line under each letter to tell the two apart.
        font 8, inverse, mirror, ruled
        font 8, inverse, mirror, ruled
        font 8, mirror, ruled
        font 8, mirror, ruled
        font 8, inverse, mirror
        font 8, inverse, mirror
        font 8, mirror
        font 8, mirror
        font 8, mirror
        org $3600
; the late Franklins': the leftmost dot in bit 6, and a lit one clear. The set with MouseText comes first, with the line.
        font 8, inverse, ruled
        font 8, inverse, ruled
        font 8, ruled
        font 8, ruled
        font 8, inverse
        font 8, inverse
        font 8
        font 8
        font 8
; the early Franklins' and the Unitron's: the leftmost dot in bit 6. The Unitron's Portuguese set comes first, with the line.
        org $4800
        font 8, ruled
        font 8, ruled
        font 8, ruled
        font 8, ruled
        font 8
        font 8
        font 8
        font 8
        font 8
