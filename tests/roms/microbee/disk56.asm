; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; The Microbee's test ROM at &E000, where the 56K model has its only ROM.
        cpu z80
        org $E000
        include body.asm
        ds $F000-$,$FF
