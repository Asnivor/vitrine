; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our own 1K for the 8048 of an Odyssey 2, a Videopac or a Videopac+: it counts the 8244's interrupts, one for each
; picture, at 20h of the 8048's RAM, and starts the cartridge at 400h.
;
; python tools/testrom/asm.py tests/roms/odyssey2/bios.asm tests/roms/odyssey2/bios.bin --size 1024
        cpu mcs48
        org 0
        jmp begin
        org 3
        jmp picture
        org 7
        retr

begin:  mov r0,#$20
        mov @r0,#0
        jmp $400

picture:
        sel rb1
        mov r7,a
        in a,p1
        mov r6,a
        mov a,#$B7              ; the 8244, for reading
        outl p1,a
        mov r0,#$A1
        movx a,@r0              ; which takes the interrupt back
        mov r0,#$20
        inc @r0
        mov a,r6
        outl p1,a
        mov a,r7
        retr
