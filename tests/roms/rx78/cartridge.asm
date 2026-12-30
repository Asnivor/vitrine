; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; A cartridge for the RX-78 as BASIC's: 16K, which our ROM finds and reads a word from.
        cpu z80
        org $2000
        db $01,"GOOD",0
