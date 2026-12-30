; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our own program for the QL's 8049. For each byte from the 68008 it sends one back, bit by bit on one line, with the answer
; to the byte before:
;   $00-$07  a column of keys    $20  nothing    $41  a pulse on the interrupt of level 5    $80 and up  a note
        cpu mcs48
        org 0
        jmp start
        ds 7-$,0
        retr
start:  mov a,#$CD              ; the loudspeaker low, no interrupt, both serial ports ready
        outl p2,a
        mov r3,#$A5
next:   mov r2,#8
.bit:   in a,p2
        jb7 .bit
        outl bus,a              ; the bit after the start bit, please
        in a,p2
        rlc a
        mov a,r4
        rlc a
        mov r4,a
        mov a,r3
        rlc a
        mov r3,a
        jc .one
        anl p2,#$7F
.one:   outl bus,a              ; the answer's is there
        orl p2,#$80
        djnz r2,.bit

        mov a,r4
        jb7 note
        jb6 pulse
        jb5 nothing
        mov r2,a
        inc r2
        mov a,#$80
.shift: rl a
        djnz r2,.shift
        outl p1,a
        ins a,bus
        mov r3,a
        jmp next
nothing: mov r3,#$5A
        jmp next
pulse:  anl p2,#$FB
        mov r2,#12
.wait:  djnz r2,.wait
        orl p2,#$04
        jmp nothing
note:   anl a,#$7F
        mov r4,a
        mov r2,#200
.wave:  orl p2,#$02
        mov a,r4
        mov r5,a
.high:  nop
        djnz r5,.high
        anl p2,#$FD
        mov a,r4
        mov r5,a
.low:   nop
        djnz r5,.low
        djnz r2,.wave
        jmp nothing
