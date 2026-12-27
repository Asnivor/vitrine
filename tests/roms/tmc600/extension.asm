; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The TMC-600's extension ROM: a byte that tmc600.asm looks for.

        cpu cdp1802
        org $4000
        db $5A
