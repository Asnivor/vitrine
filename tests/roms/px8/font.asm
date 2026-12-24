; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Stands in for the PX-8's character ROM: our letters (../common/font.asm) from code 0. The machine shows six of the eight
; dots of each line. The test's own text uses characters that it sends itself.
        cpu z80
        org 0
        include "../common/font.asm"
