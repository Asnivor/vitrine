; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our characters for the 80 columns: two sets of 128, sixteen lines each, their codes the ASCII ones. Only the lowest eight or
; fourteen lines are seen. The second set is the machine's usual one, the first is inverse.
        org 0
        ds 32*16,$E4
        font 16,inverse
        ds 32*16,$27
        ds 32*16,$E4
        font 16
        ds 32*16,$27
