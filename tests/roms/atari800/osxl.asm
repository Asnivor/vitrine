; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the XL and XE machines: 16K in the place of the operating system, with a letter where the
; self-test would be. What lies at D000 to D7FF in the chip is seen at 5000.
        cpu 6502
XL      equ 1
        org $C000
        ds $1000,$FF
        db "S"
        ds $FFF,$FF
        include "body.asm"
