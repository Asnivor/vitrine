; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our program for the 8021 in the K-2-8 of 1981. It reads a byte of the speech ROMs by their serial lines and writes VSM GOOD or
; VSM FAIL to its memory from 20h on. Then it shows K28 TEST and, in the ninth place, the keys' answer and the number of their
; column, and speaks all the sounds in turn for as long as a key is held.
;   python tools/testrom/asm.py tests/roms/k28o/k28o.asm tests/roms/k28o/k28o.bin --size 1024
; phonemes.bin and speech.bin are made by data.py.

        cpu mcs48
TEXT    equ $20
IDLE    equ $37                 ; port 0: the speech ROMs and the display's driver off, no column
; Registers: 2 the sound, 3 the column, 4 its keys, 5 what is sent, 6 how many bits, 7 the place

        org 0
        mov a,#IDLE
        outl p0,a
        mov a,#$67              ; a read, so that the address's first part is its lowest
        call order
        mov a,#$F3              ; address 0123h
        call part
        mov a,#$F2
        call part
        mov a,#$F1
        call part
        mov a,#$F0
        call part
        mov a,#$F0
        call part
        mov a,#$FF
        outl p2,a
        mov a,#$67              ; the first read only ends the address
        call order
        mov r6,#8
bits:   mov a,#$67
        call order
        in a,p2                 ; the bit is in 3
        swap a
        rlc a
        mov a,r5
        rrc a
        mov r5,a
        djnz r6,bits
        mov a,#IDLE
        outl p0,a
        mov r0,#TEXT
        mov @r0,#'V'
        inc r0
        mov @r0,#'S'
        inc r0
        mov @r0,#'M'
        inc r0
        mov @r0,#' '
        inc r0
        mov a,r5
        xrl a,#$78              ; 23h, 01h and 5Ah
        jnz fail
        mov @r0,#'G'
        inc r0
        mov @r0,#'O'
        inc r0
        mov @r0,#'O'
        inc r0
        mov @r0,#'D'
        jmp main
fail:   mov @r0,#'F'
        inc r0
        mov @r0,#'A'
        inc r0
        mov @r0,#'I'
        inc r0
        mov @r0,#'L'
        jmp main

part:   outl p2,a
        mov a,#$A7
order:  outl p0,a
        mov a,#$27
        outl p0,a
        ret

        org $100
main:   mov r3,#0
        mov r4,#0
        mov r1,#7
column: mov a,r1
        add a,#lo(LOWER-1)
        movp a,@a
        outl p2,a
        mov a,r1
        add a,#lo(UPPER-1)
        movp a,@a
        outl p0,a
        in a,p1
        cpl a
        jz none
        mov r4,a
        mov a,r1
        mov r3,a
none:   djnz r1,column
        mov a,#IDLE
        outl p0,a

        jnt1 show               ; does the voice want something?
        mov a,r3
        jz silent
        inc r2
        mov a,r2
        jmp say
silent: mov a,#$3F
say:    mov r5,a
        orl a,#$F0
        outl p2,a
        mov a,r5
        swap a
        anl a,#$03
        orl a,#$34
        outl p0,a
        orl a,#$08
        outl p0,a
        mov a,#IDLE
        outl p0,a

show:   mov a,#$17              ; the display's driver listens
        outl p0,a
        mov r7,#9
place:  mov r5,#1               ; a message begins with a 1
        mov r6,#1
        call send
        mov a,r7
        xrl a,#9
        jz keys
        mov a,r7
        add a,#lo(BARS_L-1)
        movp a,@a
        mov r5,a
        mov r6,#8
        call send
        mov a,r7
        add a,#lo(BARS_H-1)
        movp a,@a
        mov r5,a
        mov r6,#8
        call send
        mov a,r7
        add a,#lo(PLACES-1)
        movp a,@a
        mov r5,a
        mov r6,#8
        call send
        mov r5,#2               ; O26: stay on
        jmp last
keys:   mov a,r4
        mov r5,a
        mov r6,#8
        call send
        mov a,r3
        mov r5,a
        mov r6,#8
        call send
        mov r5,#0
        mov r6,#8
        call send
        mov r5,#3
last:   mov r6,#8
        call send
        mov r5,#0               ; and two more, with the clock that takes it all
        mov r6,#3
        call send
        djnz r7,place
        jmp main

send:   mov a,r5
        movd p4,a
        rr a
        mov r5,a
        djnz r6,send
        ret

LOWER:  db $FE, $FD, $FB, $F7, $FF, $FF, $FF
UPPER:  db $37, $37, $37, $37, $36, $35, $33
; K, 2, 8, a space, T, E, S, T, in the order of the driver's pins
BARS_L: db $44, $01, $11, $00, $82, $01, $11, $82
BARS_H: db $2C, $3B, $3F, $00, $01, $2D, $1D, $01
PLACES: db $01, $02, $04, $08, $10, $20, $40, $80
