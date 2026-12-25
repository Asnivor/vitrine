; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; In the place of the H8's monitor XCON-8 (computer.asm).
        cpu z80
PANEL   equ 1
DISKS   equ 1
TAPE    equ 1
USART   equ 0
        include "computer.asm"
t_title: db "VITRINE TEST ROM - HEATHKIT H8",0
        org $0800
        include "h17data.asm"             ; its upper half is the disk's ROM
