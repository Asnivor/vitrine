; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; The HP 150's characters for its tests: eight sets of 128, sixteen bytes each, a dot where a bit is 0. Bit 7 moves a
; line by half a dot. The sets are small, tall, lines from end to end, a slope, and the first four again.
        cpu 8086
        org 0
small:
        ds 32*16,$FF
        font 16, inverse
        ds 32*16,$7F
tall:
        ds 32*16,$7F
        font 16, inverse, tall
        ds 32*16,$FF
lines:
        ds 64*16,$7F
        ds 32*16,$00
        ds 32*16,$FF
        ds 64*16,$7F
        ds 32*16,$55
        ds 32*16,$2A
        ds 32*16,$FF
        font 16, inverse
        ds 32*16,$7F
        ds 32*16,$7F
        font 16, inverse, tall
        ds 32*16,$FF
        ds 64*16,$7F
        ds 32*16,$80
        ds 32*16,$FF
        ds 64*16,$7F
        ds 32*16,$DD
        ds 32*16,$AA
