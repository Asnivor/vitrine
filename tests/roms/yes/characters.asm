; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; The :YES's character ROM: two sets of 256, sixteen lines each. Ours has letters and frames in the first half of the first
; set, and patterns that tell the other parts apart.
        org 0
        include "../common/font16.asm"
        ds $1000-$,$55
        ds $1000,$F0
