; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; What the machines after the Apple II have besides: a letter for each part of their ROMs, which apple2.asm reads.
MARK    equ $A5

; ---- the China Education Computers: the first page of each of their two ROMs, and the slots' pages of the second ----
        org $0000
        db "L",MARK
        org $0100
        db "H",MARK
        org $1000
        ds 256
        db "X",MARK
        ds 254
        db "X",MARK
        ds 254
        db "X",MARK
        ds 254
        db "X",MARK
        ds 254
        db "X",MARK
        ds 254
        db "X",MARK
        ds 254
        db "X",MARK
        ds 254
        db "Y",MARK
        org $2000               ; the characters: the two chips take turns, bit 0 at the left. Digits 0 to 3, and the mark
        db $0C,$8C,$4C,$CC,MARK

; ---- the Franklin Ace 2200's ports, in its last 8K ----
        org $2800
        db "R",MARK
        org $2E00               ; the disk's page
        db "Q",MARK
        org $3000               ; and its 2K
        db "P",MARK

; ---- the Ace 500's other 16K: the ports it can choose, and what each has at $C800 ----
        org $4900
        db "1",MARK
        org $4B00
        db "3",MARK
        org $4D00
        db "5",MARK
        org $5000
        db "S",MARK
        org $6000
        db "V",MARK
        org $6A00
        db "2",MARK
        org $7800
        db "Z",MARK
