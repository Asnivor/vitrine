; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; The Microbee's test ROM at &8000, where all models but the 56K one start.
        cpu z80
        org $8000
        include body.asm
        ds $9000-$,$FF
