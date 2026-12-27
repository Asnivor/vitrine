; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The Meritums' characters, of sixteen lines of six dots, a dot being a 0: our letters from 0000, the blocks from 0400, and
; nothing from 0800. The Meritum I has the letters from @ first; test.json puts the pieces in their order.
        cpu z80
        org 0
        font 16, narrow, inverse
NONE    equ $FF
LEFT    equ $C7
RIGHT   equ $F8
BOTH    equ $C0
        include "blocks.asm"
        ds 512,$FF
