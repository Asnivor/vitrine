; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; Vitrine's own test ROM for the Organiser II with two lines, the CM, XP and LA: 32K. What it does is in body.asm.
        cpu 6800
        include "second.asm"
HALF    equ 16

        org $8000
        db 0
        org $C000
        include "body.asm"

ranges: dwbe $2000,$4000,$4000,$6000,$6000,$8000,$0400,$2000,0

banks:  rts

; Where character B is on the chip
place:  tba
        cmpa #16
        bcs .first
        adda #$40-16
.first: rts

        org $FFFC
        dwbe nmi,start
