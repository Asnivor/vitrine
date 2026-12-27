; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Time by a bit that says whether the picture is being drawn, for Z80 machines without an interrupt from it. The ROM has
; FIELD_PORT and FIELD_BIT. In place of z80_wait.asm.
; Prints how often a loop of 36 T-states goes round in a field.
count_field:
        ld b,2
        call wait
        ld hl,0
.high:  inc hl
        in a,(FIELD_PORT)
        and FIELD_BIT
        jr nz,.high
.low:   inc hl
        in a,(FIELD_PORT)
        and FIELD_BIT
        jr z,.low
        jp hex16

; B fields of nothing, up to where the bit rises
wait:   in a,(FIELD_PORT)
        and FIELD_BIT
        jr nz,wait
.low:   in a,(FIELD_PORT)
        and FIELD_BIT
        jr z,.low
        djnz wait
        ret
