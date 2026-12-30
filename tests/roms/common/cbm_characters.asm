; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; A character ROM of our own for Commodore's machines, 4K. A letter's place is its ASCII code. In the first half there are
; 32 small blocks and stripes, our letters, 32 more, and all of them reversed; the second half is stripes.
characters:
        db 0,0,0,0,0,0,0,0, $F0,$F0,$F0,$F0,0,0,0,0, $0F,$0F,$0F,$0F,0,0,0,0, $FF,$FF,$FF,$FF,0,0,0,0
        db 0,0,0,0,$F0,$F0,$F0,$F0, $F0,$F0,$F0,$F0,$F0,$F0,$F0,$F0, $0F,$0F,$0F,$0F,$F0,$F0,$F0,$F0
        db $FF,$FF,$FF,$FF,$F0,$F0,$F0,$F0, $55,$AA,$55,$AA,$55,$AA,$55,$AA, $1B,$1B,$1B,$1B,$1B,$1B,$1B,$1B
        db $80,$80,$80,$80,$80,$80,$80,$80, $FF,0,0,0,0,0,0,0, $FF,0,$FF,0,$FF,0,$FF,0, $CC,$CC,$33,$33,$CC,$CC,$33,$33
        ds 18*8,$18
        font 8
        ds 32*8,$E4
        ds 32*8,$55
        font 8,inverse
        ds 32*8,$1B
        ds $800,$3C
