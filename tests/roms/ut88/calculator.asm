; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; What stands in for the calculator ROM: only something to find at 0800.
        cpu z80
        org $0800
        db "VITRINE TEST ROM"
