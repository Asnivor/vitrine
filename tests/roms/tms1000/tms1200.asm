; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our program for Sub Wars, whose TMS1200 is a TMS1000 with two more lines. It starts in the last page.

        cpu tms1000
LINES   equ 13
        org 0
        ds $3C0, $0F
        org $3C0
        include "lights.inc"
