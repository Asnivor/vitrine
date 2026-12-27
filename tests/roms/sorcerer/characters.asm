; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The Sorcerer's characters 0 to 127, bit 7 the leftmost dot; 0 to 31 are frames.
        org 0
        ds $100,$81
        font 8
        ds $400-$,$FF
