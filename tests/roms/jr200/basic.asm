; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; What stands in the place of BASIC in the JR-200's test ROM: words at both of its ends, which the other half prints.
        cpu 6800
        org $A000
        db "BASIC ROM STARTS",0
        org $BFF0
        db "  AND ENDS",0
