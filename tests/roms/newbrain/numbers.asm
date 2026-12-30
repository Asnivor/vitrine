; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The NewBrain's other ROMs in its test ROM: each 8K begins with the number of its page.
        cpu z80
        org $0000
        ds $2000,2
        ds $2000,3
        ds $2000,4
        ds $2000,5
        ds $2000,6
        ds $2000,8
