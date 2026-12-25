; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our own characters for the Compucolor II, in the place of its ROM UF6: letters from 32 to 95, and round them
; a pattern that the other character ROM hasn't, so that the picture shows which is in.
        cpu z80
        org $0000
        ds 32*8,$A8
        include "../common/font.asm"
        ds 32*8,$50
