; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; For test ROMs on an 8080, or on a Z80 as an 8080: how much RAM there is, and whether every bit of it works. It is
; included where the program starts, as it uses no stack and no variables, and it goes on past its own end.
;   before  RAM_FIRST and RAM_END, the pages to look between (RAM_END 0: to the top)
;   after   B = the page past the last of the RAM (0: it goes to the top), C = 0 if it is good, else 1
ram:    ld hl,RAM_FIRST*256     ; each K keeps its own number if it is really there
.mark:  ld (hl),h
        ld a,h
        add a,4
        ld h,a
        cp RAM_END
        jp nz,.mark
        ld h,RAM_FIRST
.count: ld a,h
        cp (hl)
        jp nz,.counted
        cpl                     ; an open bus doesn't change
        ld (hl),a
        cp (hl)
        jp nz,.counted
        ld a,h
        add a,4
        ld h,a
        cp RAM_END
        jp nz,.count
.counted:
        ld b,h
        ld c,0
        ld h,RAM_FIRST
.fill:  ld a,l                  ; its address's bytes mixed, so that a stuck address line shows
        xor h
        ld (hl),a
        inc hl
        ld a,h
        cp b
        jp nz,.fill
        ld hl,RAM_FIRST*256
.check: ld a,l
        xor h
        cp (hl)
        jp z,.good
        ld c,1
.good:  cpl                     ; then every bit the other way
        ld (hl),a
        cp (hl)
        jp z,.good2
        ld c,1
.good2: inc hl
        ld a,h
        cp b
        jp nz,.check
