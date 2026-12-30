; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Characters of sixteen lines, in pieces that test.json puts together. For the HT-1080Z, 2K from 0000: the leftmost six dots of 128.
; For the Aster CT-80, 4K from 0000, twice: 256, the upper half being the Model I's blocks.
        cpu z80
        org 0
        ds 512,$54
        font 16
        ds 512,$A8
NONE    equ $00
LEFT    equ $F0
RIGHT   equ $0F
BOTH    equ $FF
        include "blocks.asm"
        include "blocks.asm"
