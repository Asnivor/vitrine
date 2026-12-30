; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The characters for the KC 87's test ROM, twice: the letters stand a line lower in the second set. Before, between and after
; them are patterns. The BASIC's ROM is this too, and the boot module's is a part of it.
        cpu z80
        org $0000
        db $00,$7F,$41,$5D,$55,$5D,$41,$7F
        db $FF,$81,$81,$81,$81,$81,$81,$FF
        db $80,$40,$20,$10,$08,$04,$02,$01
        db $01,$02,$04,$08,$10,$20,$40,$80
        db $AA,$55,$AA,$55,$AA,$55,$AA,$55
        ds 27*8,$3C
        font 8
        ds 32*8,$F0
        ds 32*8,$CC
        font 8
        ds 32*8,$0F
        db $FF,$FF,$FF,$FF,$FF,$FF,$FF,$FF
        ds 31*8,$C3
        db 0
        font 8
        ds 32*8,$33
        ds 32*8,$99
        font 8
        ds 32*8-1,$66
