; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our cartridge for the Adventure Vision. It fills the RAM with a pattern, starts the sound processor, and then for each half turn
; of the mirror shows all of it through the program in the 8048. The first column and the 26th show the controls. The tone comes
; and goes, loud and quiet.

        cpu mcs48
SHOW    equ $100

        org 0                   ; P12 is high after a reset: the program starts in the cartridge
        jmp start
        org SHOW                ; and never here
wrong:  jmp wrong

        org $400
start:  mov r7,#0
bank:   mov a,r7
        orl a,#$F8              ; P12 low from now on
        outl p1,a
        mov r0,#0
fill:   mov a,r0
        rl a
        xrl a,r0
        add a,r7
        movx @r0,a
        inc r0
        mov a,r0
        jnz fill
        inc r7
        mov a,r7
        xrl a,#4
        jnz bank

        mov r0,#0               ; bank 3: the byte that holds the sound processor, and the one that lets it go
        clr a
        movx @r0,a
        mov a,#$C0
        outl p2,a
        movx a,@r0
        mov a,#1
        movx @r0,a
        movx a,@r0

turn:   jt1 turn
begin:  jnt1 begin
        mov a,#$F8
        outl p1,a
        call SHOW
        mov a,#$F9
        outl p1,a
        call SHOW
        mov a,#$FA
        outl p1,a
        call SHOW

        mov a,#$F8              ; what the controls say, for the next turn
        outl p1,a
        in a,p1
        mov r0,#0
        mov r2,#5
first:  movx @r0,a
        inc r0
        djnz r2,first
        mov r0,#125
        mov r2,#5
second: movx @r0,a
        inc r0
        djnz r2,second

        inc r6                  ; the sound's order, a new one every other turn
        mov a,r6
        anl a,#$06
        swap a
        outl p2,a
        jmp turn
