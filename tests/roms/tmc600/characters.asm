; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our own character ROM for the Telmac TMC-600: lines 0 to 7 of 256 characters, and then their ninth lines. Codes 96 on
; are blocks.

        cpu cdp1802
        org 0
        ds 256,0
        font 8, narrow
        ds 160*8,$3F
        ds 256*8,0
