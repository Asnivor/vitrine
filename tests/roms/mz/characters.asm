; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own characters for the Sharp MZ family, by their ASCII codes: 4K with the leftmost dot in bit 0 for the MZ-700, 800 and
; 1500, whose second half is ruled, then 2K with it in bit 7 for the MZ-80K and 80A.
        cpu z80
        org 0
        ds $100,$81
        font 8, mirror
        ds $800-$,$3C
        ds $100,$55
        font 8, mirror, ruled
        ds $1000-$,$0F
        ds $100,$81
        font 8
        ds $1800-$,$3C
