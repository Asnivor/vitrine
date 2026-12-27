; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The Enterprise's other ROMs, 16K each: BASIC's cartridge, EXDOS 1.3's two and the early EXDOS's one. Each begins with a
; number, the page that it belongs in or $1E for the last, and ends with its opposite.
        cpu z80
        org $0000
        db $04
        org $3FFF
        db $FB
        org $4000
        db $20
        org $7FFF
        db $DF
        org $8000
        db $21
        org $BFFF
        db $DE
        org $C000
        db $1E
        org $FFFF
        db $E1
