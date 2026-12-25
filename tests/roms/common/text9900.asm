; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; Words through a video chip's data port, for the test ROMs of the TMS9900's and TMS9995's machines. VDATA is the port; R10
; is a stack that grows down; `seek` is the machine's own and sets where in the video memory R1 writes go, keeping R0, R2 and
; the rest. A text to be placed begins with its address, which the machine's CELLS is added to.

; R1: a place and a text
lineat: dect r10
        mov r11,*r10
        mov *r1+,r2
        mov r1,r0
        mov r2,r1
        ai r1,CELLS
        bl @seek
        mov r0,r1
        mov *r10+,r11
; R1: a text up to a 0
print:  movb *r1+,r0
        jeq .end
        movb r0,@VDATA
        jmp print
.end:   rt
; R0 in hexadecimal; uses R1 and R2
hexword: li r2,4
.digit: src r0,12
        mov r0,r1
        andi r1,$000F
        ai r1,$0030
        ci r1,$003A
        jl .put
        ai r1,7
.put:   swpb r1
        movb r1,@VDATA
        dec r2
        jne .digit
        rt
; its high byte
hexbyte: li r2,2
        jmp hexword.digit
; R0 in hexadecimal and a space
hexspace: dect r10
        mov r11,*r10
        bl @hexword
        mov *r10+,r11
space:  li r0,$2000
        movb r0,@VDATA
        rt
; R5 is 0: GOOD, otherwise FAULT and how many
verdict: mov r5,r5
        jne .fault
        li r1,t_good
        jmp print
.fault: li r1,t_fault
        dect r10
        mov r11,*r10
        bl @print
        mov r5,r0
        mov *r10+,r11
        jmp hexword
t_good: db "GOOD",0
t_fault: db "FAULT ",0
        align 2
