; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; For the Disc II's own Z80, in the place of its ROM: it answers each byte that the Hector sends with the opposite of it,
; and a 1 with the status of its disk controller. It uses no RAM.
        cpu z80
        org $0000
        di
        in a,($40)              ; forget what may wait there
.wait:  in a,($30)
        and $08
        jr z,.wait
        in a,($40)
        cp 1
        jr z,.status
        cpl
.send:  out ($40),a
        jr .wait
.status: in a,($60)
        jr .send
