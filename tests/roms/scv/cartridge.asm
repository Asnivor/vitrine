; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; A cartridge of 8K for scv.asm to find: its name at the start, and a program that says that it runs.
        cpu upd7801
print   equ $00C0               ; scv.asm's
        org $8000
        db "SCV8"
        lxi h,.text
        call print
        ret
.text:  db "CARTRIDGE RUNS",0
        ds $A000-$,$FF
