; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; What the 256 bytes of CMOS memory have to begin with: the clock at zero, and a word that our ROM looks for.
        cpu arm
        org 0
        ds $40,0
        db "REMEMBER"
