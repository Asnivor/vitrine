; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Atari 400 and 800: 10K in the place of the operating system.
        cpu 6502
XL      equ 0
        org $D800
        ds $800,$FF
        include "body.asm"
