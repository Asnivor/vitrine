; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our own three ROMs for the MPT-02, at 0000, 0400 and 0C00.

WORK    equ $08
BASE    equ $09
PLANES  equ 0
COLOURS equ 1
NEXT    equ $0C00
        include "console.asm"

        org $0C00
        sep r4
        db "THIRD ROM",10,0
        lbr 3
