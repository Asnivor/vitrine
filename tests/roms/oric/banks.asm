; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; In the places of the Telestrat's three cartridge ROMs: 256 bytes each, with a word to be found.
        cpu 6502
        org $0000
        db "TELEMATIC",0
        org $0100
        db "ASSEMBLER",0
        org $0200
        db "BASIC",0
        org $0300
