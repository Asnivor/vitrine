; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; A test ROM for the Cromemco CB-308, in place of its four ROMs at E000: see body.asm.
;
;   python tools/testrom/asm.py cb308.asm cb308.bin --size 4096

        cpu z80
RAM     equ $0100
RAMEND  equ $2000
STACK   equ $0100

        org $E000
        jp begin
t_name: db "CB-308 ",0
begin:
        include "body.asm"
        ds $F000-$,$FF
