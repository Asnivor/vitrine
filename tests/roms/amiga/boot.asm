; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; Our own 8K boot ROM for the Amiga 1000, whose Kickstart is in its writable memory already: it goes on there.
        cpu 68000
        org $F80000
        dwbe $1111              ; how it has to begin
        jmp start
        ds $8A-8,0
start:  move.b #3,$BFE201       ; the ROM leaves the address 0
        move.b #0,$BFE001
        jmp $FC00D2
