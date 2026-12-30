; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our own program for the 8048 of the Macintosh Plus's keyboard. When the Macintosh holds the data line low it takes eight
; bits from it, by its own clock, and then answers with the first key that isn't as it was: eight times the row, plus the
; column, with bit 7 for a key let go. The shift, caps, option and command keys are 52 to 55 hex, and 7B is nothing new.
; (Apple's has other codes, and doesn't answer so soon when nothing is new.)
        cpu mcs48
KEYS    equ $20                 ; the keys as they last were, a byte to a row
        org 0
        mov r0,#KEYS
        mov r4,#11
        clr a
.clear: mov @r0,a
        inc r0
        djnz r4,.clear

main:   orl p2,#$FF
.wait:  in a,p2
        jb7 .wait
        call pause              ; time for it to put the command there
        call pause
        mov r6,#8
.bit:   anl p2,#$BF
        call pause
        orl p2,#$40
        call pause
        djnz r6,.bit
.held:  in a,p2                 ; until it lets go of the line
        jb7 scan
        jmp .held

scan:   mov r0,#KEYS
        mov r4,#0               ; eight times the row
        mov r7,#$FE
.row:   mov a,r7
        outl p1,a
        rl a
        mov r7,a
        call row
        jnz found
        mov a,r4
        xrl a,#$40
        jnz .row
        mov a,#$FF
        outl p1,a
        anl p2,#$FE             ; rows 8 and 9 are here
        call row
        jnz found
        orl p2,#1
        anl p2,#$FD
        call row
        jnz found
        orl p2,#2
        in a,p2
        cpl a
        anl a,#$3C
        xrl a,@r0
        jnz last
        mov r5,#$7B
        jmp send
last:   mov r5,#$50
        jmp which
found:  mov r3,a
        mov a,r4                ; (the row after it has been counted already)
        add a,#$F8
        mov r5,a
        mov a,r0
        add a,#$FF
        mov r0,a
        mov a,r3
which:  mov r3,a                ; the lowest bit of A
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
        orl p2,#3
        mov r6,#8
        mov a,r5
.bit:   rlc a
        jc .one
        anl p2,#$7F
        jmp .out
.one:   orl p2,#$80
.out:   call pause
        anl p2,#$BF
        call pause
        orl p2,#$40
        call pause
        djnz r6,.bit
        jmp main

; what is new in the row that is low now; R0 and R4 go on
row:    ins a,bus
        cpl a
        xrl a,@r0
        mov r3,a
        inc r0
        mov a,r4
        add a,#8
        mov r4,a
        mov a,r3
        ret
pause:  mov r3,#30              ; some 150 us
.wait:  djnz r3,.wait
        ret
