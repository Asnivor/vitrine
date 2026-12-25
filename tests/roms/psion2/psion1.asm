; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; Vitrine's own test ROM for the first Psion Organiser: 4K. What it does is in body.asm.
        cpu 6800
LCD     equ $2000
KRESET  equ $2800
SWITCHOFF equ $2E00
KCLOCK  equ $3000
SECONDS_ON equ KRESET           ; its seconds always come
BUZZER_ON equ KRESET            ; there is no buzzer
BUZZER_OFF equ KRESET
REPORT  equ $4000
HALF    equ 8                   ; the display's one line is two of the chip's

        org $F000
        include "body.asm"

ranges: dwbe $4000,$4800,0

banks:  rts

; Where character B is on the chip
place:  tba
        cmpa #8
        bcs .first
        adda #$40-8
.first: rts

        org $FFFC
        dwbe nmi,start
