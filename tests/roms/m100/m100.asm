; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; The Model 100's, the Tandy 102's and the Olivetti M10's.
        cpu z80
        org 0
BANK_PORT equ $80               ; (nothing: there is one bank)
SERIAL_STATUS equ $D8
        include "shared.asm"
bank_values: db 0,0,0
strobe: out (CHOICE),a
        xor a
        out ($E0),a
        ld a,$04
        out ($E0),a
        xor a
        out ($E0),a
        ret
t_title: db "VITRINE TESTS THE MODEL 100",0
        include "lcd44102.asm"
