; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; The Xerox 820's keyboard, an 8748. It sends the number of each contact that has changed, its column times eight and its
; line, with bit 7 set for one that has opened. The column's number is on port 1, the eight lines, low when closed, on
; port 2, and the byte goes out on the bus with a low pulse on bit 4 of port 1.
        cpu mcs48
seen equ $20
        org 0
        mov r0,#seen
        mov r2,#16
        clr a
.clear:
        mov @r0,a
        inc r0
        djnz r2,.clear
scan:
        mov r0,#seen
        mov r3,#0
.column:
        mov a,r3
        orl a,#$F0
        outl p1,a
        in a,p2
        cpl a
        mov r5,a
        mov a,r3
        rl a
        rl a
        rl a
        mov r4,a
        call compare
        inc r0
        inc r3
        mov a,r3
        xrl a,#16
        jnz .column
        jmp scan

send:
        outl bus,a
        anl p1,#$EF
        call wait
        orl p1,#$10
wait:                           ; 1.3 ms, twice: the machine writes the last one on the screen meanwhile
        mov r1,#0
.wait:
        djnz r1,.wait
        ret
        include "../common/keys_mcs48.asm"
