; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The KC compact's colours, by the byte that sets one: blue in bits 0 and 1, red in 2 and 3, green in 4 and 5.
        cpu z80
        org $0000
        ds $40,$00
        db $15,$15,$31,$3D,$01,$0D,$11,$1D
        db $0D,$3D,$3C,$3F,$0C,$0F,$1C,$1F
        db $01,$31,$30,$33,$00,$03,$10,$13
        db $05,$35,$34,$37,$04,$07,$14,$17
        ds $800-$,$00
