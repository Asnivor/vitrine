; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; A test ROM for the Cromemco MCB-216, in place of its two ROMs at 0000: see body.asm.
;
;   python tools/testrom/asm.py mcb216.asm mcb216.bin --size 4096

        cpu z80
RAM     equ $2000
RAMEND  equ $8000
STACK   equ $2000+$400          ; it is used before the RAM is tried and after

        org $0000
        jp begin
t_name: db "MCB-216 ",0
begin:
        include "body.asm"
        ds $1000-$,$FF
