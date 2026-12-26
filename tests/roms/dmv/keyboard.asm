; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; The 8741 in the Decision Mate V's keyboard, for Vitrine's own test ROM. Port 2's low half chooses a line of keys and port 1
; reads its contacts, a 1 for a closed one. Each time the main board polls (a byte "written" to this chip), it answers one bit
; on the wire, port 2's bit 7, which it pulls low for a 1: eight of them are the number of a contact that has changed, counted
; from 1, with bit 7 set if it has opened; or 0 for nothing.
        cpu mcs48
seen    equ $20
lines   equ 13
        org 0
        jmp start
        org $10
start:  mov a,#$80
        outl p2,a
        mov r0,#seen
        mov r2,#lines
        clr a
.clear: mov @r0,a
        inc r0
        djnz r2,.clear
scan:   mov r0,#seen
        mov r3,#0
.line:  jnibf .quiet
        clr a                   ; polled with nothing to say
        call send
.quiet: mov a,r3
        orl a,#$80
        outl p2,a
        mov a,r3
        rl a
        rl a
        rl a
        inc a
        mov r4,a
        in a,p1
        mov r5,a
        call compare
        inc r0
        inc r3
        mov a,r3
        xrl a,#lines
        jnz .line
        jmp scan

; A to the main board, a bit for each poll
send:   mov r1,a
        mov r2,#8
.poll:  jnibf .poll
        in a,dbb
        mov a,r1
        rrc a
        mov r1,a
        mov a,r3
        jc .one
        orl a,#$80
.one:   outl p2,a
        djnz r2,.poll
        mov r2,#100             ; the last bit stays until it has been read
.hold:  djnz r2,.hold
        mov a,r3
        orl a,#$80
        outl p2,a
        ret
        include "../common/keys_mcs48.asm"
