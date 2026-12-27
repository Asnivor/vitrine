; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The characters of the Models III and 4: 256 of eight lines of eight dots. Those from 128 on are ours reversed.
        cpu z80
        org 0
        ds 256,$55
        font 8
        ds 256,$AA
        ds 256,$3C
        font 8, inverse
        ds 256,$C3
