; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The other ROMs of the KC 85's test ROM: the BASIC ROM's four banks begin with their numbers, CAOS's lower half with a C,
; and the D004's ROM with a D.
        cpu z80
        org $0000
        ds $2000,0
        ds $2000,1
        ds $2000,2
        ds $2000,3
        ds $2000,'C'
        ds $2000,'D'
