; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; A program of our own for the ABC 99's keys' processor, an 8035 with a third of the other processor's 6 MHz. It
; sends the number of each contact that has changed, its line times eight and its bit, with bit 7 set if it has
; opened, and clicks the loudspeaker after each.
; A line of keys is chosen by a write to the bus address $30 and the line, and read back there, high for a key that is
; down. The line to the computer is port 1's bit 0: a bit is 16 machine cycles, 8,333 a second, a start bit, eight
; bits and a stop bit. Port 1's bit 1 says that a key is held (not used here), bit 6 is the loudspeaker.
        cpu mcs48
seen equ $20                    ; what was closed in each line
lines equ 16
idle equ $FD
        org 0
        jmp start
        org $10
start:
        mov a,#idle
        outl p1,a
        mov r0,#seen
        mov r2,#lines
        clr a
.clear:
        mov @r0,a
        inc r0
        djnz r2,.clear
scan:
        mov r0,#seen
        mov r3,#0
.line:
        mov a,r3
        orl a,#$30
        mov r1,a
        movx @r1,a              ; the line
        movx a,@r1              ; and its keys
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
        xrl a,#lines
        jnz .line
        jmp scan

; A, by registers of its own. Each turn of the loop is 16 cycles: the carry brings the next bit out of R7 and takes
; a one in for the stop bit, and goes into the port's value through its top.
send:
        sel rb1
        mov r7,a
        mov r6,#10
        clr c
        cpl c
        mov a,#idle&$FE         ; the start
.bit:
        outl p1,a
        mov a,r7
        rrc a
        mov r7,a
        mov a,#idle
        rrc a
        rl a
        nop
        nop
        nop
        nop
        nop
        djnz r6,.bit
        mov a,#idle
        outl p1,a
        mov r2,#40              ; a rest, and a click
.rest:
        djnz r2,.rest
        mov r2,#60
.click:
        anl p1,#$BF
        mov r1,#30
.out:
        djnz r1,.out
        orl p1,#$40
        mov r1,#30
.in:
        djnz r1,.in
        djnz r2,.click
        sel rb0
        ret
        include "../common/keys_mcs48.asm"
