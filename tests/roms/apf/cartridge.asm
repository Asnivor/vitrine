; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; In the place of the BASIC cartridge that came with the Imagination Machine: its part of 4K at $6800, then its part of
; 8K at $8000, with words that our ROM shows. The console starts what has $BB first, but ours doesn't look.
        cpu 6800
        org $0000
        db "LOW, ",0
        ds $1000-6,$3F
        db $BB
        ds $1FEF,$3F
        db "HIGH",0
        ds 11,$3F
