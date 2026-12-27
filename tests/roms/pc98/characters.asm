; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; Our letters for the PC-98's character ROM: 8 lines of each and its block figure, and then 16 lines of each. The lowest bit
; is the leftmost dot.
        cpu 8086
        org 0
        ds 512
        font 16, mirror
        ds 2560
        ds 512
        font 16, mirror, tall
        ds 2560
