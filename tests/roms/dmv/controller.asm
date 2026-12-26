; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; The 8741 on the Decision Mate V's main board, for Vitrine's own test ROM. It asks the keyboard eight times in a row, raising
; "poll" (port 1's bit 1) and reading the wire on bit 0 a while after each: the bits of a byte, the lowest first, and a byte
; that isn't 0 goes to the Z80. A byte from the Z80 is half a period of a tone on the loudspeaker (port 2's bit 0), in loops.
        cpu mcs48
        org 0
        jmp start
        org $10
start:  mov a,#$FD
        outl p1,a
main:   jnibf poll
        in a,dbb
        mov r3,a
        mov r4,#200             ; half periods
.tone:  in a,p2
        xrl a,#1
        outl p2,a
        mov a,r3
        mov r5,a
.half:  djnz r5,.half
        djnz r4,.tone
poll:   mov r2,#8
        mov r6,#0
.bit:   orl p1,#2               ; this interrupts the keyboard's chip
        anl p1,#$FD
        mov r5,#60
.wait:  djnz r5,.wait
        in a,p1
        rrc a
        mov a,r6
        rrc a
        mov r6,a
        djnz r2,.bit
        mov a,r6
        jz .none
.full:  jobf .full
        out dbb,a
.none:  mov r5,#0
.rest:  djnz r5,.rest
        jmp main
