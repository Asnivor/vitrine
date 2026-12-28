; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; A cartridge for bbcbc.asm to find.
        cpu z80
        org $4000
        db $5A
        ds $6000-$,$FF
