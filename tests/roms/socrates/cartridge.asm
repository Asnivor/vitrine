; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; A cartridge of 32K for the test ROM, which looks at the first and the last byte.
        cpu z80
        org $0000
        db $C1
        org $7FFF
        db $C2
