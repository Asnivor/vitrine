; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Stands in for the X-07's character ROM: our letters (../common/font.asm) at their ASCII codes. The machine shows six of
; the eight dots of each line.
        cpu z80
        org 0
        ds 32*8
        include "../common/font.asm"
