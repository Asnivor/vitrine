; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our cartridge for the Microvision with an 8021. The display has sixteen rows, one at a time: a diagonal in its right half
; and, in its left, the three columns of buttons (two rows each), the knob's time and the count of the program's turns. The
; buzzer sounds while a button is down.

        cpu mcs48
        org 0
start:  mov a,#$FF
        outl p0,a
        outl p2,a
        clr a
        mov r7,a

; ---- a turn: the buttons, a column at a time ----
turn:   mov a,#$FE
        outl p0,a
        in a,p0
        cpl a
        mov r0,#$20
        mov @r0,a
        mov a,#$FD
        outl p0,a
        in a,p0
        cpl a
        inc r0
        mov @r0,a
        mov a,#$FB
        outl p0,a
        in a,p0
        cpl a
        inc r0
        mov @r0,a
        ; and the other way round: the lowest row low, the columns read
        mov a,#$EF
        outl p0,a
        in a,p0
        cpl a
        swap a
        inc r0
        mov @r0,a

; ---- the knob: from the charge to T1's fall ----
        mov a,#$0C
        outl p2,a
        clr a
        outl p2,a
        mov r1,a
wait:   inc r1
        mov a,r1
        jz full
        jt1 wait
full:   mov a,r1
        inc r0
        mov @r0,a
        inc r0                  ; the turns
        inc @r0

; ---- the buzzer ----
        mov r0,#$20
        mov a,@r0
        inc r0
        orl a,@r0
        inc r0
        orl a,@r0
        anl a,#$F0
        jz quiet
        mov a,r7
        xrl a,#$03
        mov r7,a
        jnz sound
        mov a,#$02
        mov r7,a
sound:  mov a,r7
        outl p2,a
quiet:

; ---- the rows ----
        mov r2,#$80
        mov r3,#$00
        mov r0,#$20
        mov r5,#$01
        mov r4,#16
row:    mov a,r2
        call byte
        mov a,r3
        call byte
        mov a,@r0
        call byte
        mov a,r5
        call byte
        mov a,#$03              ; the pulse, with the clock high
        outl p1,a
        mov a,#$02
        outl p1,a
        mov a,r5                ; the diagonal goes left
        rl a
        mov r5,a
        mov a,r2                ; the next row
        clr c
        rrc a
        mov r2,a
        mov a,r3
        rrc a
        mov r3,a
        mov a,r4                ; and the next byte after every other one
        rrc a
        jnc same
        inc r0
same:   djnz r4,row
        jmp turn

; ---- eight bits to the display ----
byte:   mov r6,a
        anl a,#$F0
        call nibble
        mov a,r6
        swap a
        anl a,#$F0
nibble: outl p1,a
        orl a,#$02
        outl p1,a
        ret
