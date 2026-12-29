; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The disk that disk.asm reads: thirteen sectors, of which the last (track 1, sector 2) has a text.
;
;   python tools/testrom/asm.py system.asm system.pm --size 3328

        cpu 8080
        org $0000
        ds $0C00,$E5
        db "SECTOR 12 OF OUR DISK",0
        ds $0D00-$,$1A
