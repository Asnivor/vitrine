; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The FP-1100's characters, in the uPD7801's memory from F000: bit 0 the leftmost dot, and inverted, as its writes to the picture are.
        org 0
        ds $100,$FF
        font 8, inverse, mirror
        ds $F80-$,$FF
