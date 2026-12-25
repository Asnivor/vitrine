; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; The ABC 800's own keyboard, an 8048. Its program is keyboard.asm; this says how its port 2 is wired.
        cpu mcs48
        org 0
        jmp start
; The row in A is chosen, and port 1 has its contacts then
select:
        outl p1,a               ; the row's latch is open while bit 6 of port 2 is low
        anl p2,#$BF
        orl p2,#$40
        mov a,#$FF
        outl p1,a
        ret
; The line to the computer: high, or low
high:
        anl p2,#$EF
        ret
low:
        orl p2,#$10
        ret
idle equ $40
        include "keyboard.asm"
