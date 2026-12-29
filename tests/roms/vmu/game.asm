; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; A game of ours for the Visual Memory's flash memory, with the header that a .vms file has: its sign, a pattern, a
; tone of a quarter of a second by the base timer's interrupts, a word in the work RAM, and back to the ROM.
; python tools/testrom/asm.py tests/roms/vmu/game.asm tests/roms/vmu/game.vms --size 0x600

        cpu lc86k
        include "registers.asm"

        org 0
        jmpf start
        org $1B                         ; the base timer
        clr1 BTCR, 1
        clr1 BTCR, 3
        inc TICKS
        reti

start:
        mov #$80, $02                   ; stripes over the third and fourth lines of text
        mov #1, XBNK
.next:
        ld $02
        ror
        ror
        ror
        ror
        xor #$55
        st @r2
        inc $02
        ld $02
        bnz .next
        mov #2, XBNK                    ; the game's sign
        mov #$10, $182

        mov #$F0, T1LR                  ; a period of 16 cycles
        mov #$F8, T1LC
        mov #$80, P1DDR
        mov #$80, P1FCR
        mov #$D0, T1CNT
        mov #0, TICKS
        mov #$00, BTCR
        mov #$74, BTCR                  ; 16 times in a second
        mov #$80, IE
.wait:
        set1 PCON, 0
        ld TICKS
        bne #4, .wait
        mov #0, IE
        mov #0, T1CNT
        mov #0, P1FCR

        ld LOGGED
        st VRMAD1
        mov #lo(word), TRL
        mov #hi(word), TRH
        mov #0, COUNT
.copy:
        ld COUNT
        ldc
        st VTRBF
        inc LOGGED
        inc COUNT
        ld COUNT
        bne #8, .copy
        mov #$08, EXT                   ; the ROM again
        jmpf $1F0

word:   db "GAME OK "

        org $200
        db "VITRINE TEST    "           ; its name on the unit, and on the console
        db "A TEST FOR THE VISUAL MEMORY    "
        ds 16, 0
        dw 1, 0                         ; one picture, which stays
        ds 60, 0
        ds 512, 0                       ; the picture: a plain field
