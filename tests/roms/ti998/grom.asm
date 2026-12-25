; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; What the test ROM (ti998.asm) finds in the TI-99/8's GROMs: 6K each, which begin with their number. The ports share them.
        org 0
        db $99,$01
        ds $1800-$,$11
        db $99,$02
        ds $3000-$,$22
        db $99,$03
        ds $4800-$,$33
        db $99,$04
        ds $6000-$,$44
        db $99,$05
        ds $7800-$,$55
        db $99,$06
        ds $9000-$,$66
        db $99,$07
        ds $A800-$,$77
        db $99,$08
        ds $C000-$,$88
