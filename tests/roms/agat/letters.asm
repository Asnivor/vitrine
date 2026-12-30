; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our characters for the Agats: letters at their ASCII codes, and again 128 on, where the Apple's are.
        org 0
        ds 32*8,$E4
        font 8
        ds 64*8,$32
        font 8
        ds 32*8,$55
