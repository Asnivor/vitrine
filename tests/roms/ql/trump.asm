; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; Stands in for the Trump Card's ROM, which only our own ROM for the QL looks at.
        cpu 68000
        org 0
        dwbe $4AFB,1
        db " OUR ROM",0
