; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our letters in the place of the Korvet's two sets of characters: the second is in reverse, to tell them apart.
        org 0
        ds 32*16
        font 16
        ds 160*16
        ds 32*16, 255
        font 16, inverse
        ds 160*16, 255
