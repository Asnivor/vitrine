; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The character ROM of the NewBrain's test ROM: all the first lines and so on, for rows of ten lines and, turned over, for
; rows of eight.
        cpu z80
        org $0000
        font 256, lines
        font 256, lines, inverse
