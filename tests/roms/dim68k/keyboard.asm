; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; A program of our own for the Dimension 68000's keyboard, an 8048 at 4.752 MHz. It sends the number of each contact
; that has changed, its row times eight and its bit, with bit 7 set if it has opened.
; The row goes out on port 1's low half and is latched by the PROG strobe, which an expander's instruction gives; the
; row's keys are then read on port 1, low for one that is down. The line is port 2's bit 5: a bit is 1,056 cycles, 300 a
; second, and after the eight comes a ninth, as the real keyboard sends a parity bit.
        cpu mcs48
seen equ $20                    ; what was closed in each row
rows equ 11
idle equ $FF
        org 0
        jmp start
        org $10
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
        outl p1,a
        movd p4,a               ; the strobe
        orl p1,#$FF
        in a,p1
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
        xrl a,#rows
        jnz .row
        jmp scan

; A, by registers of its own
send:
        sel rb1
        mov r7,a
        mov r6,#10
        mov a,#idle&$DF         ; the start
.bit:
        outl p2,a
        mov r2,#4
.wait:
        mov r1,#129
        djnz r1,$
        djnz r2,.wait
        mov a,r7
        clr c
        rrc a
        mov r7,a
        mov a,#idle
        jc .set
        anl a,#$DF
.set:
        djnz r6,.bit
        mov a,#idle             ; the stop, and a rest
        outl p2,a
        mov r2,#8
.stop:
        mov r1,#129
        djnz r1,$
        djnz r2,.stop
        sel rb0
        ret
        include "../common/keys_mcs48.asm"
