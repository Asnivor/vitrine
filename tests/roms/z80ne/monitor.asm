; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Z80NE's EP382 monitor slot (Z80NE and Z80NET): pages of RAM, the eight digits and
; the hex keypad, the LX388's video RAM (text, inverse, semigraphics), the LX387 keyboard at port EA, the retrace at
; EB, the NMI one-shot at port F8, and the LX385's UART reading the bytes of a tape. The report is at REPORT in RAM.
        cpu z80
        org $8000
HAS_RAM_VECTOR equ 1
        include "body.asm"
pages:  db $00,$40,$78,$DC,$FF
