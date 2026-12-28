; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our program for Ditto, whose TMS1700 has half the ROM and half of each file of the RAM: Y ends at 7.

        cpu tms1000
LINES   equ 8
        org 0
        ds $1C0, $0F
        org $1C0
        include "lights.inc"
