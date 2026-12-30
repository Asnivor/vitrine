; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our own character shapes for the CERBERUS test programs: solid blocks for 0 to 31, so that the coloured graphic
; characters show their colour, our letters for 32 to 95, and a bar for the rest.
        org 0
        ds 32*8,$FF
        font 8
        ds 160*8,$18
