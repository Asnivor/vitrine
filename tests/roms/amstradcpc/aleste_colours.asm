; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The Aleste's colours, by the byte that sets one: red in bits 0 and 1, green in 2 and 3, blue in 4 and 5. The same
; again for when the mapper is on.
        cpu z80
        org $0000
        ds $140,$00
        db $15,$15,$1C,$1F,$10,$13,$14,$17
        db $13,$1F,$0F,$3F,$03,$33,$07,$37
        db $10,$1C,$0C,$3C,$00,$30,$04,$34
        db $11,$1D,$0D,$3D,$01,$31,$05,$35
        ds $540-$,$00
        db $15,$15,$1C,$1F,$10,$13,$14,$17
        db $13,$1F,$0F,$3F,$03,$33,$07,$37
        db $10,$1C,$0C,$3C,$00,$30,$04,$34
        db $11,$1D,$0D,$3D,$01,$31,$05,$35
        ds $800-$,$00
