; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own program for the 8049 behind the PC-6001s' keyboard. The core looks at the ports for the row, by the table that
; begins at 007D (the port's value, and whether it is port 1 or 2), and takes what is to be sent when the program comes to
; 0782: R7 is its kind and R6 the byte. This one sends each key's row and bit as it goes down.
        cpu mcs48
        org 0
        jmp start
        org $10
start:  mov r0,#$20             ; nothing is held down
        mov r7,#10
        clr a
.clear: mov @r0,a
        inc r0
        djnz r7,.clear
scan:   mov r1,#$20             ; what row R4 had
        mov r4,#0
        mov r3,#$FE             ; the row's bit, on port 1 and then port 2
.row:   mov a,r4
        add a,#$F8
        jc .second
        mov a,r3
        outl p1,a
        mov a,#$FF
        outl p2,a
        jmp .read
.second: mov a,#$FF
        outl p1,a
        mov a,r3
        outl p2,a
.read:  ins a,bus
        cpl a
        mov r5,a
        mov a,@r1
        cpl a
        anl a,r5                ; the new ones
        mov r2,a
        mov a,r5
        mov @r1,a
        call report
        inc r1
        mov a,r3
        rl a
        mov r3,a
        inc r4
        mov a,r4
        xrl a,#10
        jnz .row
        jmp scan

        ds $7D-$,$00
        db $FE,1, $FD,1, $FB,1, $F7,1, $EF,1, $DF,1, $BF,1, $7F,1, $FE,0, $FD,0

report: mov r5,#0
.bit:   mov a,r2
        jb0 .down
.next:  mov a,r2
        clr c
        rrc a
        mov r2,a
        inc r5
        jnz .bit
        ret
.down:  mov a,r4
        swap a
        orl a,r5
        mov r6,a
        mov r7,#0
        call send
        jmp .next

        ds $782-$,$00
send:   nop                     ; the core has taken it
        mov r7,#2               ; and won't again
        ret
        ds $800-$,$00
