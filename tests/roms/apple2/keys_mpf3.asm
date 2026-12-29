; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; In the place of the 8035's program in the MPF-III's keyboard, the second half of its chip. Each key sends 8 times its line
; and its bit; Control, Shift and Alt 88 to 90. A code goes to the computer bit by bit, the lowest first: port 1's bit 7 is
; the data, bit 5 the clock and bit 6 the strobe. The lines are port 2's eight bits and port 1's lowest three.
;   R0  where compare keeps the last contacts    R1  the line    R2  line's bit in port 2    R3  in port 1
        cpu mcs48
        org 0
        jmp start
        org 3
        ret
        org 7
        ret
start:
        mov r0,#$20
        mov r1,#20
.clear:
        clr a
        mov @r0,a
        inc r0
        djnz r1,.clear
scan:
        mov r0,#$20
        mov r1,#0
.line:
        mov a,r1
        add a,#lines
        movp a,@a
        outl p2,a
        mov a,r1
        add a,#high
        movp a,@a
        mov r3,a
        outl p1,a
        ins a,bus
        cpl a
        mov r5,a
        mov a,r1
        rl a
        rl a
        rl a
        mov r4,a
        call compare
        inc r0
        inc r1
        mov a,r1
        xrl a,#11
        jnz .line
        mov r5,#0               ; the keys wired apart
        jt0 .shift
        mov r5,#1
.shift:
        jt1 .alt
        mov a,r5
        orl a,#2
        mov r5,a
.alt:
        jni .held               ; low while Alt is down
        jmp .scanned
.held:
        mov a,r5
        orl a,#4
        mov r5,a
.scanned:
        mov r4,#88
        call compare
        jmp scan
lines:  db $FE,$FD,$FB,$F7,$EF,$DF,$BF,$7F,$FF,$FF,$FF
high:   db $F7,$F7,$F7,$F7,$F7,$F7,$F7,$F7,$F6,$F5,$F3

; Sends the number in A, unless its bit 7 says that the key was let go.
send:
        jb7 .opened
        mov r2,a
        mov r3,#8
.bit:
        mov a,r2
        rr a
        mov r2,a
        anl a,#$80              ; the bit, with the clock and the strobe low
        orl a,#$17
        outl p1,a
        orl a,#$20
        outl p1,a
        djnz r3,.bit
        mov a,#$97
        outl p1,a
        orl a,#$40
        outl p1,a
        mov a,#$F7
        outl p1,a
.opened:
        ret
        include "../common/keys_mcs48.asm"
