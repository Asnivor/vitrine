; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; The vectors at 0 (level 1 goes to `video`), and what a TMS9995 has on its chip: its memory and the decrementer, whose interrupt counts in TICKS.
FLAGS   equ $1EE0               ; the processor's own bits on the serial bus: 0 counts events, 1 the decrementer on
WS      equ $F000
WSINT   equ $F020
WSDEC   equ $F040
TICKS   equ $F060
LOOP    equ $F070               ; a copy of the counting loop
STACK   equ $F0F0

        dwbe WS, start
        dwbe WSINT, video
        dwbe WSINT, start
        dwbe WSDEC, .tick
        dwbe WSINT, start
.tick:  inc @TICKS
        rtwp

        include "../common/tms9995_own.asm"
