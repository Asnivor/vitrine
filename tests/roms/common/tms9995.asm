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

; the memory but for the first workspace, and what follows the stack: the faults into R5. It is left clear.
ownmemory: clr r5
        li r1,WSINT
        li r0,$A5C3
.fill:  mov r0,*r1+
        ai r0,$1D35
        ci r1,$F0FA
        jne .fill
        li r1,WSINT
        li r0,$A5C3
.check: c *r1,r0
        jeq .right
        inc r5
.right: clr *r1+
        ai r0,$1D35
        ci r1,$F0FA
        jne .check
        rt

; how far it counts in a frame, and how often it comes to 0 from R7
decrementer: mov r11,r9
        bl @nextframe
        seto r0
        mov r0,@$FFFA
        li r12,FLAGS
        sbz 0
        sbo 1
        bl @nextframe
        mov @$FFFA,r0
        inv r0
        bl @hexspace
        mov r7,@$FFFA
        li r12,FLAGS
        sbz 1
        sbo 1
        bl @nextframe
        clr @TICKS
        limi 3
        bl @nextframe
        limi 0
        li r12,FLAGS
        sbz 1
        mov @TICKS,r0
        mov r9,r11
        b @hexspace
