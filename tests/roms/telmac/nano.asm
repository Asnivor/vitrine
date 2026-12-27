; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our own ROM for the Oscom Nano, a Telmac with sixteen keys.

        cpu cdp1802
BASE    equ 0
KEYS    equ 16
STAY    equ $3F                 ; bn4
        include "../common/cosmac512.asm"
