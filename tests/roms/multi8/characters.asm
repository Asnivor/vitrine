; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The MULTI 8's characters, bit 7 the leftmost dot; and its kanji ROM is the same over and over.
        org 0
        ds $100,0
        font 8
        ds $300,0
        db $FF,$81,$BD,$A5,$A5,$BD,$81,$FF
        ds $800-$,$F0
