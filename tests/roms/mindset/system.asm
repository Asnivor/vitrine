; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; The Mindset's system controller, an 8042. It takes the keyboard's bytes from the wire (see keyboard.asm) and gives them to
; the 80186, whose INT3 is low as long as one waits. A byte from the 80186 comes back with its bits turned round; one with
; A1 set sets port 2, whose bit 6 has the modules work.
        cpu mcs48
        org 0
start:
        mov r1,#$FF             ; port 2 without the interrupt
idle:
        mov a,r1
        jobf .waiting
        outl p2,a
        jmp .wire
.waiting:
        anl a,#$7F
        outl p2,a
.wire:
        jnt0 receive
        jnibf idle
        in a,dbb
        jf1 .port
        cpl a
        out dbb,a
        jmp idle
.port:
        orl a,#$80
        mov r1,a
        jmp idle

receive:                        ; somewhere in the first cycles of the start
        mov r2,#74              ; to the middle of the first bit: a bit and a half without what the loop takes
        djnz r2,$
        mov r3,#8
        mov r4,#0
.bit:                           ; 105 cycles from one jnt0 to the next
        clr c                   ; 1
        jnt0 .low               ; 2
        clr c                   ; 1
        cpl c                   ; 1
        jmp .shift              ; 2
.low:
        nop                     ; 1
        nop                     ; 1
        nop                     ; 1
        nop                     ; 1
.shift:
        mov a,r4                ; 1
        rrc a                   ; 1
        mov r4,a                ; 1
        mov r2,#45              ; 2
        djnz r2,$               ; 90
        nop                     ; 1
        djnz r3,.bit            ; 2: 105 altogether
.full:
        jobf .full              ; the last byte hasn't been taken yet
        mov a,r4
        out dbb,a
        jmp idle
