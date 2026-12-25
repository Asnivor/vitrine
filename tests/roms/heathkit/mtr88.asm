; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; In the place of the H88's monitor, MTR-88 (computer.asm).
        cpu z80
PANEL   equ 0
DISKS   equ 0
TAPE    equ 1
USART   equ 0
        include "computer.asm"
t_title: db "VITRINE TEST ROM - HEATHKIT H88",0
