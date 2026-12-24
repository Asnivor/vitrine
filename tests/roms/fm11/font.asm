; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; The characters of the FM-11's test ROMs: 16 bytes each, with the leftmost dot in bit 0. Those of 8 lines come first, and
; those of 16 in the second 4K.
        cpu 6809
        org 0
        ds $0200
        font 16, mirror
        org $1200
        font 16, mirror, tall
