; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The ABC 80's PROMs and its characters, as its video counters ask for them (src/cores/abc80/video.cpp).
        cpu z80
        org $0000               ; the horizontal one: 64 cells of a line. 2 a character, 4 the line's end, 8 the next column
        db $04
        ds 14,0
        db $08
        ds 39,$0A
        db $02
        ds 200,0
        org $0100               ; the vertical one, a line each: 2 a row's lines, 4 its last, 8 the rows count
        ds 44,0
        db $0A,$0A,$0A,$0A,$0A,$0A,$0A,$0A,$0A,$0E
        db $0A,$0A,$0A,$0A,$0A,$0A,$0A,$0A,$0A,$0E
        db $0A,$0A,$0A,$0A,$0A,$0A,$0A,$0A,$0A,$0E
        db $0A,$0A,$0A,$0A,$0A,$0A,$0A,$0A,$0A,$0E
        db $0A,$0A,$0A,$0A,$0A,$0A,$0A,$0A,$0A,$0E
        db $0A,$0A,$0A,$0A,$0A,$0A,$0A,$0A,$0A,$0E
        db $0A,$0A,$0A,$0A,$0A,$0A,$0A,$0A,$0A,$0E
        db $0A,$0A,$0A,$0A,$0A,$0A,$0A,$0A,$0A,$0E
        db $0A,$0A,$0A,$0A,$0A,$0A,$0A,$0A,$0A,$0E
        db $0A,$0A,$0A,$0A,$0A,$0A,$0A,$0A,$0A,$0E
        db $0A,$0A,$0A,$0A,$0A,$0A,$0A,$0A,$0A,$0E
        db $0A,$0A,$0A,$0A,$0A,$0A,$0A,$0A,$0A,$0E
        db $0A,$0A,$0A,$0A,$0A,$0A,$0A,$0A,$0A,$0E
        db $0A,$0A,$0A,$0A,$0A,$0A,$0A,$0A,$0A,$0E
        db $0A,$0A,$0A,$0A,$0A,$0A,$0A,$0A,$0A,$0E
        db $0A,$0A,$0A,$0A,$0A,$0A,$0A,$0A,$0A,$0E
        db $0A,$0A,$0A,$0A,$0A,$0A,$0A,$0A,$0A,$0E
        db $0A,$0A,$0A,$0A,$0A,$0A,$0A,$0A,$0A,$0E
        db $0A,$0A,$0A,$0A,$0A,$0A,$0A,$0A,$0A,$0E
        db $0A,$0A,$0A,$0A,$0A,$0A,$0A,$0A,$0A,$0E
        db $0A,$0A,$0A,$0A,$0A,$0A,$0A,$0A,$0A,$0E
        db $0A,$0A,$0A,$0A,$0A,$0A,$0A,$0A,$0A,$0E
        db $0A,$0A,$0A,$0A,$0A,$0A,$0A,$0A,$0A,$0E
        db $0A,$0A,$0A,$0A,$0A,$0A,$0A,$0A,$0A,$0E
        ds 228,0
        org $0300               ; which of the ten lines of a character
        ds 44,15
        db 0,1,2,3,4,5,6,7,8,9
        db 0,1,2,3,4,5,6,7,8,9
        db 0,1,2,3,4,5,6,7,8,9
        db 0,1,2,3,4,5,6,7,8,9
        db 0,1,2,3,4,5,6,7,8,9
        db 0,1,2,3,4,5,6,7,8,9
        db 0,1,2,3,4,5,6,7,8,9
        db 0,1,2,3,4,5,6,7,8,9
        db 0,1,2,3,4,5,6,7,8,9
        db 0,1,2,3,4,5,6,7,8,9
        db 0,1,2,3,4,5,6,7,8,9
        db 0,1,2,3,4,5,6,7,8,9
        db 0,1,2,3,4,5,6,7,8,9
        db 0,1,2,3,4,5,6,7,8,9
        db 0,1,2,3,4,5,6,7,8,9
        db 0,1,2,3,4,5,6,7,8,9
        db 0,1,2,3,4,5,6,7,8,9
        db 0,1,2,3,4,5,6,7,8,9
        db 0,1,2,3,4,5,6,7,8,9
        db 0,1,2,3,4,5,6,7,8,9
        db 0,1,2,3,4,5,6,7,8,9
        db 0,1,2,3,4,5,6,7,8,9
        db 0,1,2,3,4,5,6,7,8,9
        db 0,1,2,3,4,5,6,7,8,9
        ds 228,15
        org $0500               ; the attributes, for a line without characters and with them: 1 shown, 2 blocks from here,
        ds 128,0                ; 4 letters from here, 8 has a block
        db 0,0,0,0,0,0,0,4, 0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,2, 0,0,0,0,0,0,0,0
        ds 32,$09
        ds 32,$01
        ds 32,$09
        org $0600               ; the characters, ten lines each
        ds 320,0
        font 10
        font 10
        ds 960,0
