; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The CPC's other ROMs, 16K each: BASIC's, the disk system's, the M4 Board's and the Aleste's last. Each begins with a number
; and ends with its opposite.
        cpu z80
        org $0000
        db $BA
        org $3FFF
        db $45
        org $4000
        db $D7
        org $7FFF
        db $28
        org $8000
        db $46
        org $BFFF
        db $B9
        org $C000
        db $A3
        org $FFFF
        db $5C
