; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; In the place of the 8048's program in the later Laser 128's keyboard. It sends each key's number when it goes down: eight times
; its column and its row for the rows on port 1, 80 and its column for the function keys. The lamp is lit while Caps Lock is down.
;   R0  where compare keeps the last contacts    R1  the column    R2  port 2's other bits    R3  any key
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
        mov r2,#$D0
scan:
        mov r0,#$20
        mov r1,#0
        mov r3,#0
.column:
        mov a,r1
        orl a,r2
        outl p2,a
        in a,p1
        cpl a
        mov r5,a
        orl a,r3
        mov r3,a
        mov a,r1
        rl a
        rl a
        rl a
        mov r4,a
        call compare
        inc r0
        in a,p2                 ; the row of the function keys
        cpl a
        anl a,#$10
        swap a
        mov r5,a
        orl a,r3
        mov r3,a
        mov a,r1
        add a,#80
        mov r4,a
        call compare
        inc r0
        inc r1
        mov a,r1
        xrl a,#10
        jnz .column
        mov a,r3                ; bit 5 for any key, bit 7 low for the lamp
        jz .none
        mov a,#$70
        jmp .caps
.none:
        mov a,#$50
.caps:
        jnt1 .store
        orl a,#$80
.store:
        mov r2,a
        jmp scan
send:
        jb7 .opened
        outl bus,a
.opened:
        ret
        include "../common/keys_mcs48.asm"
