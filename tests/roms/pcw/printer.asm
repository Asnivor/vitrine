; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own program for the 8041 behind the Amstrad PCW's own printer. It answers each byte with its opposite, and a command by
; moving the head one step to the right and saying whether that has left the margin (1). The core starts it at 0040; the
; last 256 bytes, which are the Z80's first, come from pcw.asm.
        cpu mcs48
        org 0
        jmp start
        org $40
start:  mov a,#$FF
        outl p1,a
        mov a,#$31              ; both motors off, no pin
        outl p2,a
loop:   jnibf loop
        jf1 step
        in a,dbb
        cpl a
        out dbb,a
        jmp loop

step:   in a,dbb
        mov r3,#$60             ; the head's next two phases, through the shift register
        mov r2,#8
.bit:   mov a,r3
        rl a
        mov r3,a
        anl a,#1
        rl a
        rl a
        orl a,#$31
        outl p2,a
        orl a,#2
        outl p2,a
        djnz r2,.bit
        mov a,#$29              ; the strobe, and the head's motor
        outl p2,a
        mov a,#$21
        outl p2,a
.wait:  djnz r2,.wait
        mov a,#$31
        outl p2,a
        clr a
        jnt0 .margin
        inc a
.margin: out dbb,a
        jmp loop
