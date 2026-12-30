; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Z80NE's 16K BASIC EPROM slot (EP548, Z80NETB): the same tests as monitor.asm, over
; the RAM above the ROM at 4000-FFFF.
        cpu z80
        org $0000
HAS_RAM_VECTOR equ 0
        include "body.asm"
pages:  db $40,$78,$DC,$FF
