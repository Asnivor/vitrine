; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; NEC's PC-8201's.
        cpu z80
        org 0
BANK_PORT equ $A0
SERIAL_STATUS equ $D8
        include "shared.asm"
bank_values: db 0,8,12
strobe: out (CHOICE),a
        xor a
        out ($90),a
        ld a,$10
        out ($90),a
        xor a
        out ($90),a
        ret
t_title: db "VITRINE TESTS THE PC-8201",0
        include "lcd44102.asm"
