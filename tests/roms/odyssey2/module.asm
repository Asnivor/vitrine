; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The program for the chess module's and the Home Computer Module's own processors: each byte from the console goes back
; with its bits turned. The chess module takes the first 8K.
;
; python tools/testrom/asm.py tests/roms/odyssey2/module.asm tests/roms/odyssey2/module.bin --size 16384
        cpu z80
        org 0
again:  in a,($40)
        cpl
        out ($40),a
        jr again
