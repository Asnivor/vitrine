; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Altair 8800: 256 bytes at $FD00 in the turnkey monitor's place, where the machine
; starts, and 256 at $FF00 in the disk loader's. The terminal, whose program is the Heathkit's (heathkit/h19.asm),
; shows:
;   the RAM from 0 up, as far as it goes (it isn't looked for above $FBFF)
;   the disk controller without a disk: its status, which is all ones
;   loops counted while the serial board sends a character: the processor's speed
;   and then each key's code, and S with the switches A8 to A15 when they change
; Only the 8080's instructions are used.
        cpu z80
DISK    equ $08
ACIA    equ $10                 ; a 6850: control and status, then the data
SENSE   equ $FF
RAM_FIRST equ $00
RAM_END equ $FC
STACK   equ $0100

        org $FD00
start:  di
        include "../common/ram8080.asm"
found:  ld sp,STACK
        ld a,3                  ; a reset, then sixteen clocks to a bit, eight bits and a stop bit
        out (ACIA),a
        ld a,$15
        out (ACIA),a
        in a,(ACIA+1)           ; nothing from before counts
        ld hl,t_title
        call print
        ld h,b                  ; the last address of the RAM
        ld l,0
        dec hl
        call hex4
        ld a,c
        or a
        ld hl,t_good
        jp z,.good
        ld hl,t_fault
.good:  call print

        xor a                   ; the first drive
        out (DISK),a
        ld hl,t_disk
        call print
        in a,(DISK)
        call hex

; Two characters fill the board; the count is of how long it takes for the first of them to leave.
        ld hl,t_loops
        call print
        call space
        ld bc,0
.loops: inc bc
        in a,(ACIA)
        and 2
        jp z,.loops
        ld h,b
        ld l,c
        call hex4
        ld hl,t_done
        call print

        ld b,0                  ; the switches as they were last
keys:   in a,(SENSE)
        cp b
        jp z,.same
        ld b,a
        ld a,'S'
        call putc
        ld a,b
        call hex
        call space
.same:  in a,(ACIA)
        and 1
        jp z,keys
        in a,(ACIA+1)
        call hex
        call space
        jp keys

        org $FF00
print:  ld a,(hl)
        inc hl
        or a
        ret z
        call putc
        jp print

space:  ld a,' '
; A to the terminal
putc:   push af
.wait:  in a,(ACIA)
        and 2
        jp z,.wait
        pop af
        out (ACIA+1),a
        ret

; HL in hexadecimal
hex4:   ld a,h
        call hex
        ld a,l
; A in hexadecimal
hex:    push af
        rrca
        rrca
        rrca
        rrca
        call .digit
        pop af
.digit: and 15
        add a,'0'
        cp '9'+1
        jp c,putc
        add a,'A'-'9'-1
        jp putc

t_title: db "VITRINE TEST ROM - ALTAIR 8800",13,10,"RAM TO ",0
t_good: db " GOOD",0
t_fault: db " FAULT",0
t_disk: db 13,10,"DISK STATUS ",0
t_loops: db 13,10,"LOOPS A CHARACTER ",0
t_done: db 7,13,10,"DONE",13,10,0
