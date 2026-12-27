; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; The Microbee's PROM of the characters' colours in its test ROM: eight colours, bright, dark and between, and then greys and
; mixtures. Bits 5 to 3 are red, green and blue, 2 to 0 the same at half strength.
        cpu z80
        org $0000
        db $00,$24,$12,$36,$09,$2D,$1B,$3F
        db $00,$04,$02,$06,$01,$05,$03,$07
        db $00,$20,$10,$30,$08,$28,$18,$38
        db $07,$38,$22,$14,$0A,$11,$0C,$21
