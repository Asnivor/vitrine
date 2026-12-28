; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Raises the lines of the ports E to H one after another, while C, D and I hold a number that grows from round to round, so that
; every light and the loudspeaker get their turn, however a game has wired them. What the buttons answer on the ports A, B and C
; is added to the number. File 0 of the memory:
;   0: the number   1: rounds   2: what the buttons answered, and presses on the pin INT   5: HOLD

        cpu ucom4
        org $000
        jmp start

        org $008
wait:   ei                      ; a line is up
        ia
        ldi $02
        ad
        nop
        s
        ldz 1
        ip
        ldi $02
        ad
        nop
        s
        di
        li 0
pause:  inc
        jcp pause
        rt

        org $03C                ; the pin INT
        jmp pressed

        org $080
pressed:
        ldi $02
        inm
        nop
        rt

        org $100
start:  li HOLD
        ldz 5
        s
round:  ldi $01                 ; the next number
        inm
        nop
        l
        ldi $02
        ad
        nop
        ldi $00
        s
        ldz 2
        op
        ldz 8
        op
        ldz 5
        tab 3                   ; D3 stays up where HOLD says so
        ad
        ldz 3
        op
        jmp lines

        org $140
lines:
        ldz 4
        spb 0
        czp wait
        ldz 4
        rpb 0
        ldz 4
        spb 1
        czp wait
        ldz 4
        rpb 1
        ldz 4
        spb 2
        czp wait
        ldz 4
        rpb 2
        ldz 4
        spb 3
        czp wait
        ldz 4
        rpb 3
        ldz 5
        spb 0
        czp wait
        ldz 5
        rpb 0
        ldz 5
        spb 1
        czp wait
        ldz 5
        rpb 1
        ldz 5
        spb 2
        czp wait
        ldz 5
        rpb 2
        ldz 5
        spb 3
        czp wait
        ldz 5
        rpb 3
        ldz 6
        spb 0
        czp wait
        ldz 6
        rpb 0
        ldz 6
        spb 1
        czp wait
        ldz 6
        rpb 1
        ldz 6
        spb 2
        czp wait
        ldz 6
        rpb 2
        ldz 6
        spb 3
        czp wait
        ldz 6
        rpb 3
        ldz 7
        spb 0
        czp wait
        ldz 7
        rpb 0
        ldz 7
        spb 1
        czp wait
        ldz 7
        rpb 1
        ldz 7
        spb 2
        czp wait
        ldz 7
        rpb 2
        ldz 7
        spb 3
        czp wait
        ldz 7
        rpb 3
        ldz 2                   ; and what the port C answers when it holds nothing
        li 0
        op
        ip
        ldi $02
        ad
        nop
        s
        jmp round
