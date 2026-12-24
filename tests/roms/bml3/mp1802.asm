; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; What stands in the place of the MP-1802 disk interface's ROM in the Level 3's test ROM: it lies over the machine's own
; from &F800 and over the vectors.
        cpu 6809
        org $F800
        db "DISK ROM",0
        org $FFF0
        dwbe $E00C,$E00C,$E00C,$E003,$E006,$E00C,$E009,$E000
