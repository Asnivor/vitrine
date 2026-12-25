; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The loops from one interrupt to the next, in HL.
count_code:
        ld a,(FRAMES)
        ld l,a
.sync:  ld a,(FRAMES)
        cp l
        jr z,.sync
        ld l,a
        ld de,0
.loop:  inc de
        ld a,(FRAMES)
        cp l
        jr z,.loop
        ex de,hl
        ret
count_end:

