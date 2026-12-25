; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; What tells bbc.asm which BBC it is in: a page for each MOS, seen at C000. Then the signs for the sideways sockets, 16 bytes
; each: a letter twice.
        cpu 6502
        org 0
        db 1,"MODEL A OR B",0
        ds 256-$,$FF
        db 2,"MODEL B+",0
        ds 512-$,$FF
        db 3,"MASTER 128",0
        ds 768-$,$FF
        db 3,"MASTER COMPACT",0
        ds 1024-$,$FF
        db 3,"PC 128 S",0
        ds 1280-$,$FF
        db "BB",0                       ; $500: BASIC, a disc filing system, the utilities, others
        ds 1296-$,$FF
        db "DD",0
        ds 1312-$,$FF
        db "UU",0
        ds 1328-$,$FF
        db "VV",0
        ds 1344-$,$FF
