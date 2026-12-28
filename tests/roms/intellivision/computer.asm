; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The Entertainment Computer System's three ROMs for the Intellivision's test, in one: each of them begins a word
; further on, and is known by its first.
        cpu cp1610
        org 0
        dw $2020,$7070,$E0E0
        ds $1002-$,0
