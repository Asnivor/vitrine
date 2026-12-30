; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our own ROM for the COSMAC VIP. The memory is tested from $1000 on, where the board shows its own a second time and where
; no BASIC board is in the way.

        cpu cdp1802
BASE    equ $10
KEYS    equ 16
STAY    equ $36                 ; b3
        include "../common/cosmac512.asm"
