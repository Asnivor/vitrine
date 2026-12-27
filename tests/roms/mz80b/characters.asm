; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The characters for the MZ-80B, MZ-2000 and MZ-2200: 256 of eight lines, bit 7 the leftmost dot. Those that have no letter show a
; frame, and the last ones are the letters inverted.
        org 0
        ds $100,$81
        font 8
        ds $500-$,$42
        font 8, inverse
        ds $800-$,$18
