; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; The part of a keyboard's program that finds what has changed, with an 8021's instructions only. The including file gives
; send, which sends the byte in A and may change R1 and R2.
;   R5  eight contacts, a set bit for a closed one    R0  where the last ones are kept    R4  the number of the first
; Sends the number of each that has changed, with bit 7 set if it has opened. Changes R4, R5, R6, R7.
compare:
        mov a,r5
        xrl a,@r0
        jz .end
        mov r6,a
        mov a,r5
        mov @r0,a
        mov r7,#8
.contact:
        mov a,r6
        rrc a
        mov r6,a
        jnc .same
        mov a,r5
        rrc a
        mov a,r4
        jc .send
        orl a,#$80
.send:
        call send
.same:
        mov a,r5
        rr a
        mov r5,a
        inc r4
        djnz r7,.contact
.end:
        ret
