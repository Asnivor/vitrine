; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; The Tandy 200's.
        cpu z80
        org 0
BANK_PORT equ $D0
SERIAL_STATUS equ $C9
        include "shared.asm"
bank_values: db 0,4,8
t_title: db "VITRINE TESTS THE TANDY 200",0
        include "lcd61830.asm"
