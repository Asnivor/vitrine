; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Characters of our own for the EF9341, ten lines each: capitals and figures where its letters are, stripes for the rest.
;
; python tools/testrom/asm.py tests/roms/odyssey2/charset.asm tests/roms/odyssey2/charset.bin --size 2560
        cpu mcs48
        org 0
        ds 320,$11
        font 10, mirror
        ds 320,$44
        ds 640,$0F
        ds 640,$33
