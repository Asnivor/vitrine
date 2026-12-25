; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; What the test ROM (ti998.asm) finds in the TI-99/8's ROM 1, whose four parts of 8K begin with their number, and in its Pascal ROM.
        cpu tms9900
        org 0
        dwbe $8101
        ds $2000-$,$11
        dwbe $8102
        ds $4000-$,$22
        dwbe $8103
        ds $6000-$,$33
        dwbe $8104
        ds $8000-$,$44
        dwbe $8201
        ds $C000-$,$55
