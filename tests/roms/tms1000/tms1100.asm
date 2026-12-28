; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our program for the games with a TMS1100 or a TMS1400. They start in the last page of the first chapter.

        cpu tms1100
LINES   equ 11
        org 0
        ds $3C0, $0F
        org $3C0
        include "lights.inc"
