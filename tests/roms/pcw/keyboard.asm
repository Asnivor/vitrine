; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own program for the 8048 in the Amstrad PCW's keyboard, which sends bytes to sixteen places in the Z80's memory. First
; it sends the test program, whose beginning alone fits into the printer's controller: fourteen bytes at a time, then
; their number in the fifteenth place. After that it sends the eleven lines of keys, over and over.
; It is 2K, twice the real one's: seven pages of data follow this one, each with a reader of two bytes at its beginning, which
; test.json puts there.
        cpu mcs48
BLOCKS  equ 127
        org 0
        jmp start
reader: movp a,@a
        ret

start:  mov a,#$FF
        outl p1,a
        mov r7,#6               ; the data line alone moves: a message begins
.sync:  outl p2,a
        xrl a,#1
        djnz r7,.sync
        mov r2,#2               ; the place in the page, the page, the number
        mov r3,#1
        mov r4,#1
.block: mov r5,#0
.byte:  call get
        mov r6,a
        call send
        inc r5
        mov a,r5
        xrl a,#14
        jnz .byte
        mov a,r4
        mov r6,a
        call send
        inc r4
        mov a,r4
        xrl a,#BLOCKS+1
        jnz .block

scan:   mov r5,#0
        mov r1,#$FE             ; the line's bit, on port 1 and then on the top of port 2
.line:  mov a,r5
        add a,#$F8
        jc .second
        mov a,r1
        outl p1,a
        ins a,bus
        jmp .got
.second:
        mov a,#$FF
        outl p1,a
        mov a,r1
        swap a
        orl a,#$0F
        outl p2,a
        ins a,bus
.got:   cpl a
        mov r6,a
        mov a,#$FF
        outl p1,a
        call send
        mov a,r1
        rl a
        mov r1,a
        inc r5
        mov a,r5
        xrl a,#11
        jnz .line
        jmp scan

; Four bits of R5, then eight of R6: the clock's fall takes each
send:   mov a,r5
        swap a
        mov r0,#4
        call .bits
        mov a,r6
        mov r0,#8
.bits:  mov r7,a
.bit:   mov a,r7
        rl a
        mov r7,a
        anl a,#1
        orl a,#$F2
        outl p2,a
        anl a,#$FD
        outl p2,a
        djnz r0,.bit
        ret

; The next byte of the program
get:    mov a,r3
        add a,#pages-1
        jmpp @a
pages:  db .1,.2,.3,.4,.5,.6,.7
.1:     mov a,r2
        call $100
        jmp .have
.2:     mov a,r2
        call $200
        jmp .have
.3:     mov a,r2
        call $300
        jmp .have
.4:     mov a,r2
        call $400
        jmp .have
.5:     mov a,r2
        call $500
        jmp .have
.6:     mov a,r2
        call $600
        jmp .have
.7:     mov a,r2
        call $700
.have:  mov r7,a
        inc r2
        mov a,r2
        jnz .same
        mov r2,#2
        inc r3
.same:  mov a,r7
        ret
