; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; For test ROMs that lie over RAM at the bottom of the memory: tests that RAM, from a copy of the test further up. For an
; 8080, or a Z80 as an 8080, without interrupts.
;   before  LOW_RUN, where in RAM the copy goes; LOW_END, the page after the last to test; LOW_PORT, and what to write
;           there for the RAM (LOW_RAM) and for the ROM again (LOW_ROM)
;   lowram  C = 0 if it is good, else 1
lowram: ld hl,low_code
        ld de,LOW_RUN
        ld b,low_code_end-low_code
.copy:  ld a,(hl)
        ld (de),a
        inc hl
        inc de
        dec b
        jp nz,.copy
        jp LOW_RUN

low_code:
        ld a,LOW_RAM
        out (LOW_PORT),a
        ld hl,0
.fill:  ld a,l                  ; its address's bytes mixed, so that a stuck address line shows
        xor h
        cpl
        ld (hl),a
        inc hl
        ld a,h
        cp LOW_END
        jp nz,.fill+LOW_AT
        ld hl,0
        ld c,0
.check: ld a,l
        xor h
        cpl
        cp (hl)
        jp z,.good+LOW_AT
        ld c,1
.good:  inc hl
        ld a,h
        cp LOW_END
        jp nz,.check+LOW_AT
        ld a,LOW_ROM
        out (LOW_PORT),a
        ret
low_code_end:
LOW_AT  equ LOW_RUN-low_code
