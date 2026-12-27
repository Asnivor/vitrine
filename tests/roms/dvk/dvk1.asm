; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our own ROM for the MC1201.01, the board of the DVK-1 and DVK-2 with the 1801VM1: the console's at $E000, and a language's.

        cpu pdp11
        org $E000
TOP     equ $C000               ; a language's ROM may be next

        br begin
        dw halted,$00E0         ; where a HALT goes, and an error on the way there
        dw halted,$00E0

begin:  mov #$0C,@#SYSTEM       ; all of this ROM
        clr r1
        mov #TOP,r2
        mov #.tested,r5
        jmp ram
.tested:
        mov #$0200,sp
        mov r0,r4
        mov #body,r1
        mov #HOME,r2
.copy:  mov (r1)+,(r2)+
        cmp r1,#body_end
        blo .copy
        jmp @#HOME
halted: inc @#STOPS
        dw $0008                ; START: back to where it was
        include "body.asm"
