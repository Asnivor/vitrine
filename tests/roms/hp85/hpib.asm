; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's test program for the 8049 of the HP-IB interface (82937A, and the HP-86B's own): it stands for HP's
; 1820-2437. It does nothing of the HP-IB: it answers the computer through the translator chip, so that the computer's
; test ROM can see the interface's processor run. Every byte that the computer sends comes back one greater.
;
;   python tools/testrom/asm.py tests/roms/hp85/hpib.asm tests/roms/hp85/hpib.bin --size 0x800

        cpu mcs48

        org 0
        mov r0,#0               ; the translator's flags and control
        mov r1,#1               ; and its byte
loop:   movx a,@r0
        jb7 take                ; bit 7: a byte from the computer waits
        jmp loop
take:   movx a,@r1
        inc a
        movx @r1,a
        jmp loop
