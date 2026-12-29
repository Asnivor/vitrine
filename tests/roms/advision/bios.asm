; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our program for the 8048 of the Adventure Vision. The cartridge calls what is at $100, and must have P12 low for it: it shows
; fifty columns of five bytes from the bank of the RAM that is chosen.

        cpu mcs48
        org 0
here:   jmp here

        org $100
show:   mov r0,#0
        mov r2,#50
column: mov a,#$20              ; the lowest eight lights first
        outl p2,a
        movx a,@r0
        inc r0
        mov a,#$40
        outl p2,a
        movx a,@r0
        inc r0
        mov a,#$60
        outl p2,a
        movx a,@r0
        inc r0
        mov a,#$80
        outl p2,a
        movx a,@r0
        inc r0
        mov a,#$A0
        outl p2,a
        movx a,@r0
        inc r0
        mov a,#$10              ; and all of them at once
        outl p2,a
        nop
        nop
        nop                     ; 44 cycles in all: 60 microseconds
        djnz r2,column
        clr a                   ; dark, a little later
        outl p2,a
        ret
