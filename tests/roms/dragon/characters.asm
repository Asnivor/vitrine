; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The Dragon 200-E's character ROM: 256 characters' first lines, then their second lines and so on, twelve in all; and
; a page of noughts, sixteen of which take the place of the mark in dragon.asm at $BFE0.

        cpu 6809
        org 0
        ds 512,0
        font 256, lines
        ds 1536,0
