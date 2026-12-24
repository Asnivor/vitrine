; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; Either of the Mindset's sound controllers, an 8042: a rising wave, 57,000 steps a second. A byte from the 80186 is how far
; each step goes, 223 Hz each, and one with A1 set how loud it is. Each comes back with its bits turned round.
        cpu mcs48
        org 0
start:
        mov r2,#$80
        mov r3,#0
        clr a
        outl p2,a
loop:
        mov a,r2
        add a,r3
        mov r2,a
        outl p1,a
        jnibf loop
        in a,dbb
        jf1 .loudness
        mov r3,a
        cpl a
        out dbb,a
        jmp loop
.loudness:
        outl p2,a
        cpl a
        out dbb,a
        jmp loop
