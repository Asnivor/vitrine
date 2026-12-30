; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; What stands in the MSX's other ROMs, 256 bytes for each, which test.json repeats to fill it: a name, which msx.asm looks for in
; each slot. The last page has bytes &2B and &2C of an American and a Japanese BIOS.
        org 0
        db "SUB",0
        org $0100
        db "DISK",0
        org $0200
        db "KANJI",0
        org $0300
        db "FONT",0
        org $0400
        db "MUSIC",0
        org $0500
        db "OPTION",0
        org $0600
        db "FIRMWARE",0
        org $0700
        db $11,$11              ; 60 Hz, the international keyboard
        db $00,$00              ; 60 Hz, the Japanese one
