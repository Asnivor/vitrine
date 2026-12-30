; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Micron: 1K, which goes on in the TANEX's ROM at $F000. The machine has a chip for each
; half of its bytes.
        cpu 6502
        org $FC00
start:  jmp $F7FD
nmi:    jmp $F7F7
irq:    jmp $F7FA

        org $FFFA
        dw nmi
        dw start
        dw irq
