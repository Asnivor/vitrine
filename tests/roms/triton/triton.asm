; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; For the levels 4.1, 5.1 and 5.2: the first two of the board's four EPROMs.
        cpu z80
        org $0000
        jp $0040
        org $0008
        jp $0043
        org $0010
        jp $0046
        org $0018
        jp $0049
        org $0040
        include "body.asm"
