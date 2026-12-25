; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; The same for a memory behind the Z80's sixteen-bit ports: D = its first page, E = how many. Z if all is well.
port_test:
        ld b,d
        ld c,0
        ld l,e
.fill:  ld a,b
        rlca
        rlca
        rlca
        xor c
        out (c),a
        inc c
        jr nz,.fill
        inc b
        dec l
        jr nz,.fill
        ld b,d
        ld l,e
        ld e,0
.check: ld a,b
        rlca
        rlca
        rlca
        xor c
        in h,(c)
        cp h
        jr z,.good
        ld e,1
.good:  cpl
        out (c),a
        in h,(c)
        cp h
        jr z,.good2
        ld e,1
.good2: xor a
        out (c),a
        inc c
        jr nz,.check
        inc b
        dec l
        jr nz,.check
        ld a,e
        or a
        ret
