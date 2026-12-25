; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; What the keyboards of the ABC 800s run. It sends the number of each contact that has changed, its row times eight and its bit,
; with bit 7 set if it has opened: a start bit, eight bits and a stop bit, each sixteen rises of the clock on T1. The
; including file gives select, high, low and idle.
seen equ $20
rows equ 12
start:
        mov a,#idle
        outl p2,a
        mov r0,#seen
        mov r2,#rows
        clr a
.clear:
        mov @r0,a
        inc r0
        djnz r2,.clear
scan:
        mov r0,#seen
        mov r3,#0
.row:
        mov a,r3
        call select
        mov a,r3
        rl a
        rl a
        rl a
        mov r4,a
        in a,p1
        cpl a
        mov r5,a
        call compare
        inc r0
        inc r3
        mov a,r3
        xrl a,#rows
        jnz .row
        jmp scan

; A, by registers of its own
send:
        sel rb1
        mov r7,a
        mov r6,#8
        call low
        call bit
.bit:
        mov a,r7
        rrc a
        mov r7,a
        jc .one
        call low
        jmp .sent
.one:
        call high
.sent:
        call bit
        djnz r6,.bit
        call high
        call bit
        call bit
        sel rb0
        ret
bit:
        mov r5,#16
.low:   jt1 .low
.high:  jnt1 .high
        djnz r5,.low
        ret
        include "../common/keys_mcs48.asm"
