; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; A test of RAM that needs no stack and no variable, for the test ROMs of Z80 machines. It has no address of its own in
; it, so it also runs where it has been copied to.
; In:  HL the first byte, DE how many, the same in HL' and DE', IX where to go on.
; Out: A 1 for a fault, or 0, and the zero flag to go with it. Interrupts are off.
; Each cell gets its address's bytes mixed, so that a stuck address line shows, and then every bit the other way.
ramtest:
.fill:  ld a,l
        xor h
        xor $55
        ld (hl),a
        inc hl
        dec de
        ld a,d
        or e
        jr nz,.fill
        exx
        ld b,0
.check: ld a,l
        xor h
        xor $55
        cp (hl)
        jr z,.good
        ld b,1
.good:  cpl
        ld (hl),a
        cp (hl)
        jr z,.good2
        ld b,1
.good2: inc hl
        dec de
        ld a,d
        or e
        jr nz,.check
        ld a,b
        or a
        jp (ix)
