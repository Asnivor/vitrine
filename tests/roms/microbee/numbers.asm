; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; The Microbee's other ROMs in its test ROM: 4K or 8K that begin with the start of their address, and where several share
; one with their number.
        cpu z80
        org $0000
        ds $1000,$90
        ds $1000,$A0
        ds $1000,$B0
        ds $1000,$E0
        ds $1000,$E1
        ds $1000,$FF
        ds $2000,$C0
        ds $2000,$C1
        ds $2000,$C5
