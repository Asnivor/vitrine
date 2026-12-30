; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; The FM-7's boot ROM, for either place of its switch: the larger ROM, main.asm, is switched on and entered.
        cpu 6809
        org $FE00
        orcc #$50
        lda abs:$FD0F
        jmp $8000
