; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; The ABC 77, an 8035 with a ROM. Its program is keyboard.asm; this says how its port 2 is wired.
        cpu mcs48
        org 0
        jmp start
; The row in A is chosen, and port 1 has its contacts then
select:
        db $3C                  ; MOVD P4,A: PROG opens the row's latch on port 2's low half
        ret
; The line to the computer: high, or low
high:
        orl p2,#$20
        ret
low:
        anl p2,#$DF
        ret
idle equ $6F
        include "keyboard.asm"
