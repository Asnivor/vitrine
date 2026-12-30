; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; A cartridge for the Studio II and the MPT-02, as an ST2 file: two pages, for 0400 and 0C00.

        cpu cdp1802
        org 0
        db "RCA2",3
        org 64
        db $04,$0C
        org $100
        sep r4
        db "CARTRIDGE",10,0
        lbr $0C00
        org $200
        sep r4
        db "AND MORE",10,0
        lbr 3
