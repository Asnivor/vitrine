; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; What tells pet.asm which machine it is in. First, 256 bytes for each editor ROM, seen at $E000: the columns, whether there
; is a 6845, its registers 0 to 13, then the ROM's name. Then a line for each BASIC, seen at $C000 or $B000.
        cpu 6502
        org 0
        db 40,0                         ; 0: the first PETs
        ds 14,0
        db "FIRST",0
        ds 256-$,$FF
        db 40,0                         ; 1: BASIC 2, the graphics keyboard
        ds 14,0
        db "2 GRAPHICS",0
        ds 512-$,$FF
        db 40,0                         ; 2: BASIC 2, the business keyboard
        ds 14,0
        db "2 BUSINESS",0
        ds 768-$,$FF
        db 40,1,49,40,41,15,39,0,25,32,0,9,0,0,16,0             ; 3: 400 lines of 50
        db "40 COLUMNS 50 HZ",0
        ds 1024-$,$FF
        db 40,1,49,40,41,15,32,3,25,29,0,9,0,0,16,0             ; 4: 333 lines
        db "40 COLUMNS 60 HZ",0
        ds 1280-$,$FF
        db 80,1,50,40,40,15,38,2,25,32,0,9,0,0,16,0             ; 5: 392 lines of 51
        db "80 COLUMNS 50 HZ",0
        ds 1536-$,$FF
        db 80,1,49,40,41,15,32,3,25,29,0,9,0,0,16,0             ; 6
        db "80 COLUMNS 60 HZ",0
        ds 1792-$,$FF
        db 80,1,58,40,44,15,32,9,25,30,0,9,0,0,16,0             ; 7: 339 lines of 59
        db "8296",0
        ds 2048-$,$FF
        db "1",0                        ; $800: the BASICs
        ds 2064-$,$FF
        db "2",0
        ds 2080-$,$FF
        db "4",0
        ds 2096-$,$FF
