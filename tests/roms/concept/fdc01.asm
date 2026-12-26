; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; The 8-inch floppy controller card's PROM of 32 bytes, as our own table: the eight letters by which a program knows
; the card, and nothing after them.
        org 0
        db "CORVUS01"
        ds 24,$FF
