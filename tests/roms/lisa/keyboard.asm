; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; The keyboard's 8049. It sends 80 and its number, BF, as Apple's does after a reset, and then a byte for every key that
; goes down or up: the contact's number and 16, with bit 7 set as it goes down. The numbers are not Apple's.
;
; A byte waits for the computer's pulse on the line. Then the line is low for 26 cycles (65 us), and has the eight bits,
; the lowest first, for 26 cycles each.
        cpu mcs48
seen equ $20            ; the keys that are down, a byte for each of the twelve columns
        org 0
start:  mov r0,#seen
        mov r2,#12
        clr a
.clear: mov @r0,a
        inc r0
        djnz r2,.clear
        mov a,#$80
        call send
        in a,p2         ; the switches, which say whose keyboard it is
        anl a,#$3F
        orl a,#$80
        call send

scan:   mov r1,#seen
        mov r3,#0
.column: mov a,r3
        outl p1,a       ; latched; then the port reads the rows
        mov a,#$FF
        outl p1,a
        in a,p1
        cpl a
        xrl a,@r1
        jz .next
        mov r6,#0       ; the first row that changed, and its bit
        mov r7,#1
.row:   jb0 .found
        rr a
        mov r5,a
        mov a,r7
        rl a
        mov r7,a
        mov a,r5
        inc r6
        jmp .row
.found: mov a,r7
        xrl a,@r1
        mov @r1,a
        mov a,r3
        rl a
        rl a
        rl a
        add a,r6
        add a,#16
        mov r5,a
        mov a,@r1
        anl a,r7
        jz .up
        mov a,r5
        orl a,#$80
        mov r5,a
.up:    mov a,r5
        call send
.next:  inc r1
        inc r3
        mov a,r3
        xrl a,#12
        jnz .column
        jmp scan

send:   mov r5,a
.wait:  jni .pulse
        jmp .wait
.pulse: jni .pulse
        anl p2,#$7F
        mov r6,#8
        nop
        nop
.bit:   mov r2,#6
.hold:  djnz r2,.hold
        nop
        mov a,r5
        rrc a
        mov r5,a
        jc .one
        anl p2,#$7F
        jmp .done
.one:   orl p2,#$80
        nop
        nop
.done:  djnz r6,.bit
        mov r2,#11
.last:  djnz r2,.last
        orl p2,#$80
        ret
