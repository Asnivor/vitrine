; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; A cartridge for gamepock.asm to find.
        cpu upd7801
        org $4000
        db $5A
        ds $6000-$,$FF
