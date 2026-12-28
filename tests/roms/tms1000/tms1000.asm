; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our program for the games with a TMS1000 or a TMS0970. They start in the last page.

        cpu tms1000
LINES   equ 11
        org 0
        ds $3C0, $0F
        org $3C0
        include "lights.inc"
