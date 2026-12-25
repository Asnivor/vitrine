; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; The Kaypro's keyboard, an 8049 at 6 MHz. It sends the number of each contact that has changed, its row times eight and its bit,
; with bit 7 set if it has opened. CTRL, CAPS LOCK and SHIFT, which have lines of their own, are row 11. A byte from the computer
; comes back after a beep with it for its pitch.
; The bus has the row in its low half; port 2 has those three keys, the loudspeaker on bit 5 and the line on bit 7. A bit is
; 1,333 cycles, 300 a second.
        cpu mcs48
seen equ $20                    ; what was closed in each row
rows equ 12
idle equ $DF
        org 0
        jmp start
        org $10
start:
        mov a,#idle
        outl p2,a
        mov r0,#seen
        mov r2,#rows
        clr a
.clear:
        mov @r0,a
        inc r0
        djnz r2,.clear
scan:
        mov r0,#seen
        mov r3,#0
.row:
        jnt1 receive
        mov a,r3
        outl bus,a
        rl a
        rl a
        rl a
        mov r4,a
        mov a,r3
        xrl a,#rows-1
        jz .own
        in a,p1
        jmp .read
.own:
        in a,p2
        orl a,#$F8
.read:
        cpl a
        mov r5,a
        call compare
        inc r0
        inc r3
        mov a,r3
        xrl a,#rows
        jnz .row
        jmp scan

receive:
        mov r2,#6               ; to the middle of the first bit
.half:
        mov r1,#165
        djnz r1,$
        djnz r2,.half
        mov r3,#8
        mov r4,#0
.bit:
        clr c
        jnt1 .low
        cpl c
.low:
        mov a,r4
        rrc a
        mov r4,a
        mov r2,#5
.wait:
        mov r1,#129
        djnz r1,$
        djnz r2,.wait
        djnz r3,.bit
        mov r6,#60
        mov r5,#idle
.beep:
        mov a,r5
        xrl a,#$20
        mov r5,a
        outl p2,a
        mov a,r4
        mov r2,a
.pitch:
        mov r1,#40
        djnz r1,$
        djnz r2,.pitch
        djnz r6,.beep
        mov a,#idle
        outl p2,a
        mov a,r4
        call send
        jmp scan

; A, by registers of its own
send:
        sel rb1
        mov r7,a
        mov r6,#9
        mov a,#idle&$7F         ; the start
.bit:
        outl p2,a
        mov r2,#5
.wait:
        mov r1,#129
        djnz r1,$
        djnz r2,.wait
        mov a,r7
        rrc a
        mov r7,a
        mov a,#idle
        jc .set
        anl a,#$7F
.set:
        djnz r6,.bit
        mov a,#idle             ; two stop bits
        outl p2,a
        mov r2,#10
.stop:
        mov r1,#129
        djnz r1,$
        djnz r2,.stop
        sel rb0
        ret
        include "../common/keys_mcs48.asm"
