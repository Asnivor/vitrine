; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; The NSC810, the interrupts' mask and the clock, which every Husky has at the same places.
PORT_A  equ $00
PORT_B  equ $01
PORT_C  equ $02
DIR_A   equ $04
DIR_B   equ $05
DIR_C   equ $06
T0_LOW  equ $10
T0_HIGH equ $11
T1_LOW  equ $12
T1_HIGH equ $13
T0_STOP equ $14
T0_START equ $15
T1_STOP equ $16
T1_START equ $17
T0_MODE equ $18
T1_MODE equ $19
CLOCK   equ $40                 ; its registers, four bits each
SECONDS equ CLOCK+2
MINUTES equ CLOCK+4
OUT_HOLD equ $83                ; 0 turns the machine off
MASK    equ $BB
RSTA    equ $08                 ; timer 1's interrupt
AGAIN   equ 3                   ; a timer's mode: count, and start again

; What the clock should say at the start, and that it moves: a second or so of the serial timer's patience.
clock_test:
        ld hl,t_clock
        call print
        ld bc,0                 ; long enough for a tenth of a second
        in a,(CLOCK+1)
        and 15
        ld e,a
.wait:  in a,(CLOCK+1)
        and 15
        cp e
        jr nz,.moved
        dec bc
        ld a,b
        or c
        jr nz,.wait
        inc a                   ; it stands still
        jr .say
.moved: in a,(MINUTES)
        and 15
.say:   jp verdict

; Loops counted from one of timer 1's interrupts to the next.
speed_test:
        ld hl,t_speed
        call print
        ld a,(TICKS)
        ld e,a
.edge:  ld a,(TICKS)
        cp e
        jr z,.edge
        ld e,a
        ld hl,0
.count: inc hl
        ld a,(TICKS)
        cp e
        jr z,.count
        jp hex16

t_clock: db "CLOCK ",0
t_speed: db 13,"LOOPS ",0
t_on:   db "ON AGAIN, RAM KEPT          ",0
