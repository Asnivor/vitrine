; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; A cartridge for the Champion 2711's test: the console's program calls it with R5. It adds up its own 2K words, of which
; the last makes the sum nothing.
        cpu cp1610
SAY     equ $0803
TEXT    equ $A0

        org $1000
        dw $2A55
        movr r5,r3
        mvii #$1000,r4
        clrr r1
.sum:   add@ r4,r1
        cmpi #$1800,r4
        bneq .sum
        tstr r1
        bneq .bad
        mvii #GOOD,r4
        b .say
.bad:   mvii #FAULT,r4
.say:   mvii #TEXT+32,r5
        jsr r6,SAY
        jr r3
GOOD:   db "CART GOOD"
        dw -1
FAULT:  db "CART FAULT"
        dw -1
        org $1400
        dw $1234,$5678,$9ABC,$DEF0
        org $17FF
        dw LAST
LAST    equ $8FB2
