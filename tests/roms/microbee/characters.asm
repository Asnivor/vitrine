; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; The Microbee's characters in its test ROM: 128 of 16 lines, and the same turned over.
        cpu z80
        org $0000
        ds 512,0
        font 16
        ds 512,0
        ds 512,$FF
        font 16, inverse
        ds 512,$FF
