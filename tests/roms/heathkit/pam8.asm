; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; In the place of the H8's first monitor, PAM-8, with the serial line of its H8-5 board (computer.asm).
        cpu z80
PANEL   equ 1
DISKS   equ 1
TAPE    equ 1
USART   equ 1
        include "computer.asm"
t_title: db "VITRINE TEST ROM - HEATHKIT H8, H8-5",0
