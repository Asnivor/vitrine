; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The characters of every PC-6001: 256 of sixteen lines, letters in their places, inverted from A0, blocks elsewhere.
        org 0
        ds $200,$81
        font 16
        ds $A00-$,$3C
        font 16, inverse
        ds $1000-$,$F0
