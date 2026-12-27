; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The ADAM's other ROMs, 8K each: the start-up program's second and third, and the last one's two halves. Each begins with a
; number and ends with its opposite.
        cpu z80
        org $0000
        db $A2
        org $1FFF
        db $5D
        org $2000
        db $A3
        org $3FFF
        db $5C
        org $4000
        db $E0
        org $5FFF
        db $1F
        org $6000
        db $E1
        org $7FFF
        db $1E
