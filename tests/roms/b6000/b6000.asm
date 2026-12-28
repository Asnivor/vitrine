; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our program for the games with a B6000, which starts at $1C0.

        cpu b6000
        org 0
        ds $1C0, 0
        org $1C0
        include "lights.inc"
