; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; What the test ROM (ti99.asm) finds in the TI-99/4A's three GROMs: 6K each, which begin with their number.
        org 0
        db $99,$01
        ds $1800-$,$11
        db $99,$02
        ds $3000-$,$22
        db $99,$03
        ds $4800-$,$33
