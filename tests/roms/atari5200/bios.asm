; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; What stands in for the Atari 5200's ROM: our letters, a start at the address that the cartridge has at $BFFE, and
; interrupts that go on through the RAM, at $0200 the NMI and at $0202 the IRQ.
        cpu 6502
        org $F800
        font 8
        ds 32*8,$36

        org $FC00
start:  sei
        cld
        ldx #0
        stx $D400               ; no picture and no interrupts
        stx $D40E
        stx $E80E
        ldx #$FF
        txs
        jmp ($BFFE)
nmi:    jmp ($0200)
irq:    jmp ($0202)

        org $FFFA
        dw nmi
        dw start
        dw irq
