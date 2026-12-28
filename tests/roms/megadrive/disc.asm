; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The disc for the Mega-CD's test ROM: 24 sectors of 2048 bytes, the seventeenth with an ISO 9660 disc's mark and a text.
        cpu 68000
        org 0
        db "SEGADISCSYSTEM  "
        ds $8000-16
        db 1,"CD001",1,0
        db "VITRINE TEST DISC",0
        org $8800
        db $FF,"CD001",1
        ds $C000-$8807
