; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; Our own ROM for the Macintosh SE, SE FDHD and Classic: where their chips are, and the tests.
        cpu 68000
BUS     equ 1
SCCR    equ $9FFFF8
SCCW    equ $BFFFF9
IWM     equ $DFE1FF
        include "old_mac.asm"
