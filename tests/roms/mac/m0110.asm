; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our own program for the 8021 of the first Macintosh's keyboard, as m0110a.asm is for the next one's: the rows are at
; other pins, the shift, caps, option and command keys are 48 to 4B hex, and a watchdog wants P21, which is row 0, to go
; low twenty times a second.
        cpu mcs48
KEYS    equ $20
        org 0
        mov r0,#KEYS
        mov r4,#10
        clr a
.clear: mov @r0,a
        inc r0
        djnz r4,.clear

main:   mov a,#$FF
        movx @r0,a              ; (OUTL P0,A on this chip: the clock is P07)
        mov a,#$FD              ; the watchdog
        outl p2,a
        mov a,#$FF
        outl p2,a
        in a,p2
        rrc a
        jc main
        call pause              ; time for it to put the command there
        call pause
        mov r6,#8
.bit:   mov a,#$7F
        movx @r0,a
        call pause
        mov a,#$FF
        movx @r0,a
        call pause
        djnz r6,.bit
.held:  in a,p2
        rrc a
        jnc .held

        mov r0,#KEYS
        mov r4,#0
        mov a,#$FD
        outl p2,a
        call row
        jnz found
        mov a,#$FF
        outl p2,a
        mov r7,#$FE
.row:   mov a,r7
        outl p1,a
        rl a
        mov r7,a
        call row
        jnz found
        mov a,r4
        xrl a,#$48
        jnz .row
        call others
        xrl a,@r0
        jnz last
        mov r5,#$7B
        jmp send
last:   mov r5,#$48
        jmp which
found:  mov r3,a
        mov a,r4
        add a,#$F8
        mov r5,a
        mov a,r0
        add a,#$FF
        mov r0,a
        mov a,r3
which:  mov r3,a
        mov r2,#1
.next:  mov a,r3
        anl a,r2
        jnz .it
        mov a,r2
        rl a
        mov r2,a
        inc r5
        jmp .next
.it:    mov a,@r0
        xrl a,r2
        mov @r0,a
        anl a,r2
        jnz send
        mov a,r5
        orl a,#$80
        mov r5,a

send:   mov a,#$FF
        outl p1,a
        mov r6,#8
.bit:   mov a,r5
        rlc a
        mov r5,a
        mov a,#$FE
        jnc .out
        mov a,#$FF
.out:   outl p2,a
        call pause
        mov a,#$7F
        movx @r0,a
        call pause
        mov a,#$FF
        movx @r0,a
        call pause
        djnz r6,.bit
        jmp main

row:    ins a,bus               ; (IN A,P0)
        orl a,#$C0
        cpl a
        xrl a,@r0
        mov r3,a
        inc r0
        mov a,r4
        add a,#8
        mov r4,a
        mov a,r3
        ret
others: mov r3,#0               ; shift, caps, option and command, from the lowest bit up
        in a,p2
        cpl a
        rr a
        rr a
        mov r2,a                ; shift and command
        anl a,#1
        mov r3,a
        mov a,r2
        anl a,#2
        rl a
        rl a
        orl a,r3
        mov r3,a
        ins a,bus
        cpl a
        anl a,#$40
        swap a
        rr a
        orl a,r3
        mov r3,a
        jt1 .end
        mov a,r3
        orl a,#4
        mov r3,a
.end:   mov a,r3
        ret
pause:  mov r3,#7
.wait:  djnz r3,.wait
        ret
