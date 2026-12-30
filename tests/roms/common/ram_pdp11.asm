; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Memory tested with registers alone, for the PDP-11's processors, so it needs no stack: put the return address in r5 and
; `jmp ram`. Every word holds its address and then the opposite of it, and is left at nought.
;   r1  the first address; kept
;   r2  the address after the last ($10000 is 0); kept
; gives r0, the bits that were wrong, with the flags for it. Changes r3 and r4.

ram:    clr r0
        mov r1,r3
.fill:  mov r3,r4
        mov r4,(r3)+
        cmp r3,r2
        bne .fill
        mov r1,r3
.turn:  mov (r3),r4
        sub r3,r4
        bis r4,r0
        mov r3,r4
        com r4
        mov r4,(r3)+
        cmp r3,r2
        bne .turn
        mov r1,r3
.last:  mov (r3),r4
        com r4
        sub r3,r4
        bis r4,r0
        clr (r3)+
        cmp r3,r2
        bne .last
        tst r0
        jmp (r5)
