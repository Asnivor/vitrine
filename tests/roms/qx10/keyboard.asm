; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; The QX-10's keyboard, an 8049. It sends the number of each contact that has changed, its row times eight and its bit, with
; bit 7 set if it has opened. A byte from the computer goes to the lights, and comes back.
; Port 1 has the row in its low half and the line on bit 7, and the bus the contacts, a 1 for a closed one. The computer sends
; the clock of both lines, upside down on T0; a line changes as the clock falls and counts as it rises. T1 is the line from it.
        cpu mcs48
seen equ $20
rows equ 16
        org 0
        jmp start
        org $10
start:
        clr a
        outl p2,a
        mov r0,#seen
        mov r2,#rows
.clear:
        mov @r0,a
        inc r0
        djnz r2,.clear
scan:
        mov r0,#seen
        mov r3,#0
.row:
        jnt1 receive
        mov a,r3
        orl a,#$F0
        outl p1,a
        mov a,r3
        rl a
        rl a
        rl a
        mov r4,a
        ins a,bus
        mov r5,a
        call compare
        inc r0
        inc r3
        mov a,r3
        xrl a,#rows
        jnz .row
        jmp scan

receive:
.start: jt0 .start              ; the start bit counts now
        mov r3,#8
        mov r4,#0
.bit:
        jnt0 .bit
.rise:  jt0 .rise
        clr c
        jnt1 .low
        cpl c
.low:
        mov a,r4
        rrc a
        mov r4,a
        djnz r3,.bit
        mov r3,#2               ; the parity and the stop bit
.rest:
        jnt0 .rest
.rest2: jt0 .rest2
        djnz r3,.rest
        mov a,r4
        outl p2,a
        call send
        jmp scan

; A, by registers of its own
send:
        sel rb1
        mov r7,a
        mov r5,#0               ; its bits, added up
        mov r6,#8
        clr a
        call line
.bit:
        mov a,r7
        rrc a
        mov r7,a
        clr a
        jnc .zero
        mov a,r5
        cpl a
        mov r5,a
        mov a,#$80
.zero:
        call line
        djnz r6,.bit
        mov a,r5                ; even parity
        anl a,#$80
        call line
        mov a,#$80
        call line
        call line
        sel rb0
        ret
; A's bit 7 to the computer, as the clock falls
line:
        orl a,#$7F
        mov r4,a
.high:  jt0 .high
.fall:  jnt0 .fall
        mov a,r4
        outl p1,a
        ret
        include "../common/keys_mcs48.asm"
