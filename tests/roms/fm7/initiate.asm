; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; The FM-77AV's first ROM, which starts it with the vectors in its last bytes, and which main.asm switches off.
        cpu 6809
        org $6000
start:  orcc #$50
        lda abs:$FD0F
        jmp $8000
        org $7FF0
        dwbe start,start,start,start,start,start,start,start
