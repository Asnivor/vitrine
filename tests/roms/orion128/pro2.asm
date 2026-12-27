; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; What stands in for the Orion-Pro's second BIOS ROM, 32K: each page of 8K begins with its number.
        cpu z80
        org 0
        db 0
        ds $1FFF,$FF
        db 1
        ds $1FFF,$FF
        db 2
        ds $1FFF,$FF
        db 3
