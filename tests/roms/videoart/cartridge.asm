; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; A cartridge for the test ROM: it looks at the first and the last byte.
        cpu 6805
        org $0000
        db $5A
        org $3FFF
        db $A5
