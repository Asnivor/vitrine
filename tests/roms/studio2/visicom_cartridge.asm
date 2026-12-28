; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; A cartridge for the Visicom, at 0800.

        cpu cdp1802
        org 0
        sep r4
        db "CARTRIDGE",10,0
        lbr 3
