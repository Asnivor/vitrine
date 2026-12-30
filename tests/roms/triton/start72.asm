; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The level 7.2's first EPROM, which goes to the program on the card; and what the EPROMs without a program hold: each is a
; piece of 1K from the second K on, a byte further than the one before, so that its last byte is its number.
        cpu z80
        org $0000
        jp $E000
        org $0008
        jp $E003
        org $0010
        jp $E006
        org $0018
        jp $E009
        org $0400
        ds $3FF,$FF
        db $03,$04,$11,$12,$13,$14,$15,$16,$17,$18,$23,$24,$25,$26,$27,$28
