; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the CoBra: the boot EPROM. It tests the RAM as the reset leaves it (the machine's lowest 16K
; at $8000, the screen at $C000, and the 16K behind the screen with bit 6 of port $FE low), copies the other EPROM
; (cobra.asm) from $4000 to the RAM at $8000, and drops bit 7 of R, which puts that RAM at $0000.
        cpu z80
RESULTS equ $BFF0               ; $3FF0 once the RAM is at $0000

        org $0000
        di
        ld a,$47
        out ($FE),a
        ld hl,$8000
        ld de,$8000
        exx
        ld hl,$8000
        ld de,$8000
        exx
        ld ix,.first
        jp ramtest
.first: ld ($BFF0),a
        ld a,$07                ; the RAM behind the screen's
        out ($FE),a
        ld hl,$C000
        ld de,$4000
        exx
        ld hl,$C000
        ld de,$4000
        exx
        ld ix,.second
        jp ramtest
.second:
        ld ($BFF1),a
; that it is another 16K
        ld hl,$C000
        ld (hl),$AA
        ld a,$47
        out ($FE),a
        ld (hl),$55
        ld a,$07
        out ($FE),a
        ld a,(hl)
        sub $AA
        ld b,a
        ld a,$47
        out ($FE),a
        ld a,(hl)
        sub $55
        or b
        ld ($BFF2),a
        ld hl,$4000
        ld de,$8000
        ld bc,$3F00
        ldir
        ld ix,$0100             ; cobra.asm's start
        jp switch

        include "../common/z80_ram.asm"

        org $0780
        include "cobra_switch.asm"
