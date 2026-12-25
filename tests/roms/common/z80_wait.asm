; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; Time by the interrupts that z80_tick.asm counts.
; Prints how often a loop of 35 T-states goes round between two ticks: the processor's speed, and what stops it.
count_loops:
        ld a,(TICKS)
        ld l,a
.sync:  ld a,(TICKS)
        cp l
        jr z,.sync
        ld l,a
        ld de,0
.loop:  inc de
        ld a,(TICKS)
        cp l
        jr z,.loop
        ex de,hl
        jp hex16

; B ticks of nothing
wait:   halt
        djnz wait
        ret
