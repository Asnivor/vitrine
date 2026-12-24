; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; The Mindset's keyboard controller, an 8749. Each of thirteen lines that has changed goes to the system's controller as two
; bytes: the line's number, with bit 4 for its ninth contact, and its eight contacts, a set bit for a closed one. Lines 0 to
; 10 are keys, 11 the joystick, and 12 the mouse's buttons with the low half of its steps across.
;
; Port 2's bit 6 is the wire. A byte is low for 88 cycles, and then eight bits, the lowest first, 88 cycles each: 105 of the
; other controller's, whose clock is faster.
        cpu mcs48
seen equ $20                    ; what was sent of each line, and the number with its ninth contact
numbers equ $30
lines equ 13
        org 0
start:
        mov r0,#seen
        mov r2,#32
        clr a
.clear:
        mov @r0,a
        inc r0
        djnz r2,.clear
        mov r0,#numbers         ; nothing is closed: the first lines to go are the closed ones
        mov r2,#lines
.number:
        mov @r0,a
        inc r0
        inc a
        djnz r2,.number

scan:
        mov r0,#seen
        mov r1,#numbers
        mov r3,#0
.line:
        mov a,r3
        call select
        mov r4,#0
        jt1 .open
        mov r4,#$10
.open:
        ins a,bus
        cpl a
        mov r5,a                ; the contacts
        mov a,#$FF
        outl p1,a
        outl p2,a
        mov a,r3
        orl a,r4
        mov r4,a                ; the number
        xrl a,@r1
        jnz .changed
        mov a,r5
        xrl a,@r0
        jz .next
.changed:
        mov a,r4
        mov @r1,a
        call send
        mov a,r5
        mov @r0,a
        call send
.next:
        inc r0
        inc r1
        inc r3
        mov a,r3
        xrl a,#lines
        jnz .line
        jmp scan

; Pulls the select line of the line A low.
select:
        mov r6,a
        add a,#256-8
        jc .high
        mov a,r6
        call bit
        cpl a
        outl p1,a
        ret
.high:
        mov r6,a
        add a,#256-3
        jc .others
        mov a,r6
        call bit
        cpl a
        outl p2,a
        ret
.others:                        ; the joystick is bit 5; the mouse bit 7, across bit 4 and the low half bit 3
        jnz .mouse
        mov a,#$DF
        outl p2,a
        ret
.mouse:
        mov a,#$7F
        outl p2,a
        ret

; A = 1 shifted up by A.
bit:
        inc a
        mov r7,a
        mov a,#$80
.shift:
        rl a
        djnz r7,.shift
        ret

send:
        mov r6,#9
        mov r7,a
        mov a,#$BF              ; the start
        outl p2,a
.bit:                           ; 88 cycles from one outl to the next
        mov r2,#37              ; 2 + 74
        djnz r2,$
        nop                     ; 1
        mov a,r7                ; 1
        jb0 .one                ; 2
        mov a,#$BF              ; 2
        jmp .set                ; 2
.one:
        mov a,#$FF              ; 2
        jmp .set                ; 2
.set:
        djnz r6,.more           ; 2
        mov a,#$FF              ; the wire rests for three bits
        outl p2,a
        mov r2,#150
        djnz r2,$
        ret
.more:
        outl p2,a               ; 2
        mov a,r7                ; 1
        rr a                    ; 1
        mov r7,a                ; 1: with the 2 of the outl, 88 altogether
        jmp .bit                ; 2
