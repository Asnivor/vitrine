; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; Two cartridges for the Microbee's test ROM, which shows each ROM's first byte: pak.mbp is the first 16K of this, whose
; halves differ, and net.mbn the last 4K.
        cpu z80
        org $0000
        ds $2000,$C7
        ds $2000,$CF
        ds $1000,$E7
