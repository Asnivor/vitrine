; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; The displays' characters in our own letters: 2K with eight lines for each, and 2K of nothing, which are the monochrome
; adapter's lower lines. test.json makes the 8K ROM from them: the colour adapter's letters are its last 2K.
        cpu 8086
        org 0
        ds 256,$55
        include "../common/font.asm"
        ds 1280,$F0
        ds 2048
