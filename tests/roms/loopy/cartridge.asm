; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; A cartridge of 4K for the Loopy's test: the header that the ones sold have, and a program that our ROM calls.
; python tools/testrom/asm.py tests/roms/loopy/cartridge.asm tests/roms/loopy/cartridge.bin --size 0x1000

        cpu sh2                         ; only what the SH-1 has too
        org $0E000000
        long $0E000080                  ; where the program begins
        long $0E000FFE                  ; where the ROM ends
        long 0                          ; its sum, which our ROM doesn't look at
        long $FFFFFFFF
        long $02000000,$02001FFF        ; 8K of RAM with a battery
        long $FFFFFFFE

        org $0E000080
; the sum of the numbers below
        mov.l @(from,pc),r1
        mov #4,r2
        mov #0,r0
.add:   mov.l @r1+,r3
        add r3,r0
        add #-1,r2
        tst r2,r2
        bf .add
        rts
        nop
        align 4
from:   long numbers
numbers: long 1,2,3,$56495452
