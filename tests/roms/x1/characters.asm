; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own characters for the Sharp X1 and X1 turbo: 8 by 8 for all 256 codes, 2K; then the turbo's 16 lines, 4K.
        cpu z80
        org 0
        ds $100-$,$18
        font 8
        ds $800-$,$66
        ds $200,$AA
        font 16
        ds $1800-$,$3C
