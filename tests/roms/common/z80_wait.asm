; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; Time by the interrupts that z80_tick.asm counts.
        include "../common/z80_loops.asm"

; B ticks of nothing
wait:   halt
        djnz wait
        ret
