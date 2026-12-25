; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; At the same address in both of the CoBra's test EPROMs, as the memory under it changes while it runs. Bit 7 of R up:
; the boot map. Down again: BASIC's if bit 6 of port $FE is low, CP/M's if it is high. Goes on at IX.
switch: ld a,$80
        ld r,a
        nop
        nop
        xor a
        ld r,a
        nop
        nop
        jp (ix)
