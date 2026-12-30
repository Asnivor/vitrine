; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; For test ROMs on an 8080, or on a Z80 as an 8080, with a stack: whether every bit of a piece of memory works.
;   before  H = its first page, B = the page past its last (0: to the top)
;   after   Z set if it does; it is left full of zeros; every register has changed
region: push hl
        ld l,0
        ld d,l
.fill:  ld a,l                  ; its address's bytes mixed, so that a stuck address line shows
        xor h
        ld (hl),a
        inc l
        jp nz,.fill
        inc h
        ld a,h
        cp b
        jp nz,.fill
        pop hl
        ld l,0
.check: ld a,l
        xor h
        cp (hl)
        jp z,.good
        ld d,1
.good:  cpl                     ; then every bit the other way
        ld (hl),a
        cp (hl)
        jp z,.good2
        ld d,1
.good2: ld (hl),0
        inc l
        jp nz,.check
        inc h
        ld a,h
        cp b
        jp nz,.check
        ld a,d
        or a
        ret
