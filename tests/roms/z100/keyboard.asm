; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; The Zenith Z-100's keyboard, an 8041A. It gives the processors the number of each key that has changed, its column times
; eight and its row, with bit 7 set for one let go. Those with a line of their own are 60 to 63, and Control is 64. Any data
; comes back turned over; command 1 is a click and command 2 the bell.
;
; Port 2: the column's number in the lowest four bits, which with bit 7 also start the beeper: bit 7 going up is a click,
; and bit 1 or 7 going up from both low the bell.
        cpu mcs48
seen equ $20
        org 0
        mov r0,#seen
        mov r2,#13
        clr a
.clear:
        mov @r0,a
        inc r0
        djnz r2,.clear
scan:
        mov r0,#seen
        mov r3,#0
.column:
        call listen
        mov a,r3
        orl a,#$80
        outl p2,a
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
        xrl a,#12
        jnz .column

        mov r5,#0               ; the keys on lines of their own
        mov r7,#4
        mov a,#$8F
.alone:
        outl p2,a
        mov r6,a
        clr c
        jt1 .up
        cpl c
.up:
        mov a,r5
        jnc .open
        orl a,#$80
.open:
        rl a
        mov r5,a
        mov a,r6
        add a,#$FF
        djnz r7,.alone
        mov a,r5
        jt0 .no_control
        orl a,#$10
.no_control:
        mov r5,a
        mov r4,#$60
        call compare
        jmp scan

send:
        jobf send
        out dbb,a
        ret

        org $80
listen:
        jnibf .end
        in a,dbb
        jf1 .command
        cpl a
        jmp send
.command:
        xrl a,#1
        jz .click
        mov a,#$80              ; both low, and then only bit 1
        outl p2,a
        clr a
        outl p2,a
        mov a,#$02
        outl p2,a
        ret
.click:
        mov a,#$02
        outl p2,a
        mov a,#$82
        outl p2,a
.end:
        ret

        include "../common/keys_mcs48.asm"
