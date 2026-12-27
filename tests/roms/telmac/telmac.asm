; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our own ROM for the Telmac 1800 and the Telmac 2000, whose keyboard has 64 places.

        cpu cdp1802
BASE    equ 0
KEYS    equ 64
STAY    equ $36                 ; b3
        include "../common/cosmac512.asm"
