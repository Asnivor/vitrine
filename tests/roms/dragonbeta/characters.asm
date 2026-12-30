; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The Dragon Beta's character ROM: two sets of 256 characters of 16 lines, the second one light on dark.

        cpu 6809
        org 0
        ds 512,0
        font 16
        org $1000
        ds 512,$FF
        font 16, inverse
        org $1FFF
        db 0
