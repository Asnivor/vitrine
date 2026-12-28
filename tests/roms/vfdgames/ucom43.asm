; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our program for the uPD553 as Epoch's Galaxy II has it: ten grids on the ports C, D and E, plates on F to I, buttons on A
; and B, the loudspeaker on E3. The plates of F show file 0 of the memory and those of G file 1, a cell to a grid:
;   file 0: port A, port B, frames, frames by sixteens, 15 for a good memory, sums, and the last interrupt's
;   file 1: what the timer said at once and when it was over, what the exchanges left, and the flags
; Frames whose number has its bit 2 set buzz.

        cpu ucom4
        org $000
        jmp start
        org $008
wait:   ldi $02
        tmb 2
        jcp quiet
        seb 3
quiet:  li 0
        jmp longer
        org $03C                ; the pin INT, which this game doesn't use; Bandai's Galaxian has its button there
        ldi $06
        inm
        nop
        ei
        rt

longer: inc
        jcp longer
        reb 3
        rt

        org $100
frame:
        ldi $00                 ; grid 0
        l
        ldz 5
        op
        ldi $10
        l
        ldz 6
        op
        li 1
        ldz 7
        op
        li 1
        ldz 8
        op
        ldz 2
        spb 0
        czp wait
        ldz 2
        rpb 0

        ldi $01                 ; grid 1
        l
        ldz 5
        op
        ldi $11
        l
        ldz 6
        op
        li 4
        ldz 7
        op
        li 2
        ldz 8
        op
        ldz 2
        spb 1
        czp wait
        ldz 2
        rpb 1

        ldi $02                 ; grid 2
        l
        ldz 5
        op
        ldi $12
        l
        ldz 6
        op
        li 7
        ldz 7
        op
        li 3
        ldz 8
        op
        ldz 2
        spb 2
        czp wait
        ldz 2
        rpb 2

        ldi $03                 ; grid 3
        l
        ldz 5
        op
        ldi $13
        l
        ldz 6
        op
        li 10
        ldz 7
        op
        li 4
        ldz 8
        op
        ldz 2
        spb 3
        czp wait
        ldz 2
        rpb 3

        ldi $04                 ; grid 4
        l
        ldz 5
        op
        ldi $14
        l
        ldz 6
        op
        li 13
        ldz 7
        op
        li 5
        ldz 8
        op
        ldz 3
        spb 0
        czp wait
        ldz 3
        rpb 0

        ldi $05                 ; grid 5
        l
        ldz 5
        op
        ldi $15
        l
        ldz 6
        op
        li 0
        ldz 7
        op
        li 6
        ldz 8
        op
        ldz 3
        spb 1
        czp wait
        ldz 3
        rpb 1

        ldi $06                 ; grid 6
        l
        ldz 5
        op
        ldi $16
        l
        ldz 6
        op
        li 3
        ldz 7
        op
        li 7
        ldz 8
        op
        ldz 3
        spb 2
        czp wait
        ldz 3
        rpb 2

        ldi $07                 ; grid 7
        l
        ldz 5
        op
        ldi $17
        l
        ldz 6
        op
        li 6
        ldz 7
        op
        li 0
        ldz 8
        op
        ldz 3
        spb 3
        czp wait
        ldz 3
        rpb 3

        ldi $08                 ; grid 8
        l
        ldz 5
        op
        ldi $18
        l
        ldz 6
        op
        li 9
        ldz 7
        op
        li 1
        ldz 8
        op
        ldz 4
        spb 0
        czp wait
        ldz 4
        rpb 0

        ldi $09                 ; grid 9
        l
        ldz 5
        op
        ldi $19
        l
        ldz 6
        op
        li 12
        ldz 7
        op
        li 2
        ldz 8
        op
        ldz 4
        spb 1
        czp wait
        ldz 4
        rpb 1
        jmp ends

        org $200                ; the inputs and the counts
ends:   ia
        ldi $00
        s
        ldz 1
        ip
        ldi $01
        s
        ldi $02
        inm
        jcp timing
        ind
        inm
        nop
timing: cla                     ; the timer: 63 times 3 instruction cycles
        stm 2
        ttm
        inc
        ldi $10
        s
        ldi $11
        cla
        s
count:  inm
        ttm
        jcp count
        jmp frame

        org $300                ; the start: the memory there and back
start:  ldi $00
fill:   tla
        xi
        jcp fill
        ldi $0F
check:  tla
        cm
        jmp frame
        xd
        jcp check
        ldi $04
        li 15
        s
        ldi $05                 ; 7 + 9 + 1, corrected for a decimal digit: 7
        li 9
        s
        stc
        li 7
        adc
        daa
        s
        li 5                    ; what goes to the registers and comes back
        taz
        li 10
        xaz
        ldi $12
        s
        li 6
        ldi $13
        xls
        xhr
        xls
        xhr
        s
        sfb 0
        fbt 0
        jcp flags
        ldi $14
        li 9
        s
flags:  ei
        jmp frame
