; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; The MS 1502's characters in our own letters: 2K, four times in the machine's ROM.
        cpu 8086
        org 0
        ds 256,$55
        include "../common/font.asm"
        ds 1280,$F0
