; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; Tests RAM without using any: D = its first page, C = how many pages (0 for 256), IX = where to go on. E is 0 if all
; is well. The RAM is left full of noughts. It can be copied and run anywhere.
; Each byte gets its address's halves mixed, so that a stuck address line shows, and then every bit the other way.
ram_test:
        ld h,d
        ld l,0
        ld b,c
.fill:  ld a,h
        rlca
        rlca
        rlca
        xor l
        ld (hl),a
        inc l
        jr nz,.fill
        inc h
        djnz .fill
        ld h,d
        ld b,c
        ld e,0
.check: ld a,h
        rlca
        rlca
        rlca
        xor l
        cp (hl)
        jr z,.good
        ld e,1
.good:  cpl
        ld (hl),a
        cp (hl)
        jr z,.good2
        ld e,1
.good2: ld (hl),0
        inc l
        jr nz,.check
        inc h
        djnz .check
        jp (ix)
ram_test_end:
