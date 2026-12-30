; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our program for the uPD552 as Tomy's Tennis has it: eleven grids on the ports G to I, plates on C, D and F, two strobes on
; E0 and E1 for the buttons of A and B, which are high at rest, and the loudspeaker on E2. The plates of C show file 0 of
; the memory and those of D file 1, a cell to a grid:
;   file 0: A and B with E0, A and B with E1, frames, frames by sixteens, 15 for a good memory, sums
;   file 1: a pattern
; Frames whose number has its bit 2 set buzz.

        cpu ucom4
        org $000
        jmp start
        org $008
wait:   ldi $04
        tmb 2
        jcp quiet
        seb 2
quiet:  li 0
        jmp longer
        org $03C
        rt                      ; nothing interrupts here

        org $040
longer: inc
        jcp longer
        reb 2
        rt

        org $100
frame:
        ldi $00                 ; grid 0
        l
        ldz 2
        op
        ldi $10
        l
        ldz 3
        op
        li 3
        ldz 5
        op
        ldz 6
        spb 0
        czp wait
        ldz 6
        rpb 0

        ldi $01                 ; grid 1
        l
        ldz 2
        op
        ldi $11
        l
        ldz 3
        op
        li 8
        ldz 5
        op
        ldz 6
        spb 1
        czp wait
        ldz 6
        rpb 1

        ldi $02                 ; grid 2
        l
        ldz 2
        op
        ldi $12
        l
        ldz 3
        op
        li 13
        ldz 5
        op
        ldz 6
        spb 2
        czp wait
        ldz 6
        rpb 2

        ldi $03                 ; grid 3
        l
        ldz 2
        op
        ldi $13
        l
        ldz 3
        op
        li 2
        ldz 5
        op
        ldz 6
        spb 3
        czp wait
        ldz 6
        rpb 3

        ldi $04                 ; grid 4
        l
        ldz 2
        op
        ldi $14
        l
        ldz 3
        op
        li 7
        ldz 5
        op
        ldz 7
        spb 0
        czp wait
        ldz 7
        rpb 0

        ldi $05                 ; grid 5
        l
        ldz 2
        op
        ldi $15
        l
        ldz 3
        op
        li 12
        ldz 5
        op
        ldz 7
        spb 1
        czp wait
        ldz 7
        rpb 1

        ldi $06                 ; grid 6
        l
        ldz 2
        op
        ldi $16
        l
        ldz 3
        op
        li 1
        ldz 5
        op
        ldz 7
        spb 2
        czp wait
        ldz 7
        rpb 2

        ldi $07                 ; grid 7
        l
        ldz 2
        op
        ldi $17
        l
        ldz 3
        op
        li 6
        ldz 5
        op
        ldz 7
        spb 3
        czp wait
        ldz 7
        rpb 3

        ldi $08                 ; grid 8
        l
        ldz 2
        op
        ldi $18
        l
        ldz 3
        op
        li 11
        ldz 5
        op
        ldz 8
        spb 0
        czp wait
        ldz 8
        rpb 0

        ldi $09                 ; grid 9
        l
        ldz 2
        op
        ldi $19
        l
        ldz 3
        op
        li 0
        ldz 5
        op
        ldz 8
        spb 1
        czp wait
        ldz 8
        rpb 1

        ldi $0A                 ; grid 10
        l
        ldz 2
        op
        ldi $1A
        l
        ldz 3
        op
        li 5
        ldz 5
        op
        ldz 8
        spb 2
        czp wait
        ldz 8
        rpb 2
        jmp ends

        org $200
ends:   seb 0
        ia
        ldi $00
        s
        ldz 1
        ip
        ldi $01
        s
        reb 0
        seb 1
        ia
        ldi $02
        s
        ldz 1
        ip
        ldi $03
        s
        reb 1
        ldi $04
        l
        inc
        jcp store
        s
        ldi $05
        l
        inc
        nop
store:  s
        jmp frame

        org $300
start:  ldi $10                 ; the memory there and back
fill:   tla
        xi
        jcp fill
        ldi $1F
check:  tla
        cm
        jmp frame
        xd
        jcp check
        ldi $06
        li 15
        s
        ldi $07                 ; 3 less 5, by the complement: 14
        li 5
        s
        li 3
        cia
        ad
        nop
        cia
        s
        jmp frame
