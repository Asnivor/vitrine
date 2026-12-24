; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; The characters of the JR-200's test ROM, which the keyboard's processor sends: our letters, and patterns for the rest.
        cpu 6800
        org 0
        ds 64,$11
        ds 64,$33
        ds 64,$0F
        ds 64,$AA
        include "../common/font.asm"
        ds 64,$55
        ds 64,$F0
        ds 64,$CC
        ds 64,$FF
        ds 512,$99
        ds 512,$3C
