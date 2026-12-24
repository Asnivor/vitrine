; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; The Victor 9000's keyboard, an 8021. It sends the number of each key that has changed, its row times eight and its column,
; with bit 7 set for one let go: eight bits, the highest first, each on the data line when the ready line goes up.
;
; Port 2: 1 low takes the row's number from port 1, 2 is ready, 4 low is the thirteenth row, 8 is the data. The machine
; answers on T1, which is up once it has heard all eight and down again when it has read them.
        cpu mcs48
seen equ $20
        org 0
        mov r0,#seen
        mov r2,#13
        clr a
.clear:
        mov @r0,a
        inc r0
        djnz r2,.clear
scan:
        mov r0,#seen
        mov r3,#0
.row:
        mov a,r3
        outl p1,a
        xrl a,#12
        jz .last
        mov a,#$0E
        jmp .strobe
.last:
        mov a,#$0F              ; no row by its number
        outl p1,a
        mov a,#$0A
.strobe:
        outl p2,a
        mov a,#$0F
        outl p2,a
        mov a,#$FF
        outl p1,a
        in a,p1
        cpl a
        mov r5,a
        mov a,r3
        rl a
        rl a
        rl a
        mov r4,a
        call compare
        inc r0
        inc r3
        mov a,r3
        xrl a,#13
        jnz .row
        jmp scan

send:
        mov r1,a
        mov r2,#8
.bit:
        mov a,r1
        rl a
        mov r1,a
        rrc a                   ; the bit that was the highest
        jc .one
        mov a,#$05
        outl p2,a
        mov a,#$07
        jmp .ready
.one:
        mov a,#$0D
        outl p2,a
        mov a,#$0F
.ready:
        outl p2,a
        djnz r2,.bit
.heard:
        jnt1 .heard
.read:
        jt1 .read
        ret

        org $80
        include "../common/keys_mcs48.asm"
