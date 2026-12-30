; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; A cartridge for gamemaster.asm to find.
        cpu upd7810
        org $8000
        db $5A
        ds $A000-$,$FF
