; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; The other end of the TI-99/8's test ROM (ti998.asm): a program for the HX5102 disk drive's own processor. It takes the messages for
; device 65h, and answers the byte after the address with its opposite, to which a number in the second ROM is added.
        cpu tms9900
WS      equ $F000
STATE   equ $F7F2               ; the Hexbus chip
DATA    equ $F7F0
TRANSMIT equ $F7F8
CONTROL equ $F7FA

        org 0
        dwbe WS, start
start:  li r9,$4000             ; nothing until a message begins
        movb r9,@CONTROL
        bl @byte
        ci r4,$6500
        jne start
        bl @byte
        inv r4
        andi r4,$FF00
        ab @number,r4
        li r3,2000              ; the console has to turn to listening
.turn:  dec r3
        jne .turn
        mov r4,r0
        sla r0,4                ; the lower half first
        bl @half
        mov r4,r0
        bl @half
        jmp start

; a byte, into R4
byte:   mov r11,r8
        bl @nibble
        mov r0,r4
        srl r4,4
        bl @nibble
        soc r0,r4
        b *r8
nibble: movb @STATE,r0
        jlt .here
        jmp nibble
.here:  li r0,$1000
        movb r0,@CONTROL
        clr r0
        movb @DATA,r0
        clr r1
        movb r1,@CONTROL
        rt
; R0's upper half byte
half:   movb r0,@TRANSMIT
        li r0,$1000
        movb r0,@CONTROL
        li r3,60
.held:  dec r3
        jne .held
        clr r0
        movb r0,@CONTROL
        li r3,60
.free:  dec r3
        jne .free
        rt
        ds $2000-$,$FF
number: db $07
        ds $4000-$,$FF
