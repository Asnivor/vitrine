; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our own ROM for the MC1201.02, the DVK-3's board with the 1801VM2: the console's, at $C000 of the HALT mode, where only
; two instructions reach the machine's 56K.

        cpu pdp11
        org $C000
TOP     equ $E000
HALTRAM equ $E000               ; 8K for this mode alone

        dw begin,$01E0
        dw halted,$01E0
        ds $C078-$,0
        dw halted,$01E0,halted,$01E0

begin:  mov #HALTRAM,r1
        clr r2
        mov #.tested,r5
        jmp ram
.tested:
        mov r0,r4
        mov #TOP,r5             ; the USER mode's memory, from the top down: each word holds the address after it
.fill:  mov r5,r0
        dw $0019                ; mov r0,-(r5) there
        tst r5
        bne .fill
.check: dw $0011                ; mov (r5)+,r0 there
        sub r5,r0
        bis r0,r4
        cmp r5,#TOP
        bne .check
.turn:  mov r5,r0
        com r0
        dw $0019
        tst r5
        bne .turn
.last:  dw $0011
        com r0
        sub r5,r0
        bis r0,r4
        cmp r5,#TOP
        bne .last

        mov #body_end,r1        ; the rest runs there
        mov #body_end-body+HOME,r5
.copy:  mov -(r1),r0
        dw $0019
        cmp r1,#body
        bne .copy
        mov #$0200,sp
        mov #HOME,r0            ; the address, the status, and START
        dw $001A
        mov #$80,r0
        dw $001C
        dw $0008

; The button, or a HALT: it is counted, and the program goes on.
halted: mov r0,@#HALTRAM
        mov r5,@#HALTRAM+2
        inc @#HALTRAM+4
        mov @#HALTRAM+4,r0
        mov #STOPS+2,r5
        dw $0019
        mov @#HALTRAM,r0
        mov @#HALTRAM+2,r5
        dw $0008
        include "body.asm"
