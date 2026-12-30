; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; The cartridge of the Jaguar's test: a line of words for the boot ROM to show.
        cpu 68000
        org $800000
        db "VITRINE CARTRIDGE",0
