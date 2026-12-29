; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our program for the games on a COP410, COP420 or COP444, and for both chips of those that have two.

        include "lines.inc"

        org $1A0
lower:  rc                      ; SK falls
        jmp keep

last:   lei 4                   ; SIO shifts, and fills with SI
        nop
        nop
        nop
        nop
        xas
        lbi 0,11
        add
        x 0
        ret
