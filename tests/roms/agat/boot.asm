; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; What stands for the boot ROMs of the two controllers: a byte to know each by, and code that comes back.
        cpu 6502
        org $C600
        db $5A
        rts
        ds 254,$FF
        db $A5
        rts
        ds 254,$FF
