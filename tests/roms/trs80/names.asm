; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; What test.json puts at 0040 of trs80.asm's ROM: the machine's kind, by the bits that are named there, and its name.
        cpu z80
        org 0
        db $00,"LEVEL I"
        ds $10-$,0
        db $00,"LEVEL II"
        ds $20-$,0
        db $01,"MODEL III"
        ds $30-$,0
        db $03,"MODEL 4"
        ds $40-$,0
        db $07,"MODEL 4P"
        ds $50-$,0
        db $08,"GENIE"
        ds $60-$,0
        db $10,"LNW80"
        ds $70-$,0
        db $20,"ASTER CT-80"
        ds $80-$,0
        db $41,"CP-500"
        ds $90-$,0
        db $80,"MERITUM I"
        ds $A0-$,0
        db $80,"MERITUM II"
        ds $B0-$,0
