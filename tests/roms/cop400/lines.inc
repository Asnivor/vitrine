; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Takes the lines of D and G low one after another, and then all of them, while L holds a number that grows from round to round,
; and SO and SK go up and down; so every light and the loudspeaker get their turn, however a game has wired them. What the
; buttons answer on G, IN, L and SI is added to the number's upper half. It keeps to the COP410's 512 bytes, 32 nibbles and two
; levels of stack. Register 0 of the memory:
;   0: the number   9: D   10: G   11: what the buttons answered   12: scratch

        cpu cop400
        org 0
        clra
        lbi 0,0
        stii 0
        stii 0
        stii 0
        stii 0
round:  lbi 0,0                 ; the next number
        ld 0
        aisc 1
        nop
        x 0
        lbi 0,9
        stii 14
        stii 15
        jsr step
        lbi 0,9
        stii 13
        stii 15
        jsr step
        lbi 0,9
        stii 11
        stii 15
        jsr step
        lbi 0,9
        stii 7
        stii 15
        jsr step
        lbi 0,9
        stii 15
        stii 14
        jsr step
        lbi 0,9
        stii 15
        stii 13
        jsr step
        lbi 0,9
        stii 15
        stii 11
        jsr step
        lbi 0,9
        stii 15
        stii 7
        jsr step
        lbi 0,9
        stii 0
        stii 0
        jsr step
        jmp round

        org $100
step:   lbi 0,9
        ld 0
        cab
        obd
        lbi 0,10
        omg
        lbi 0,11
        ld 0
        lbi 0,0
        add
        camq
        lei 13                  ; L driven, SO high
        sc
        xas                     ; SK high
        jsr wait
        lei 5                   ; SO low
        jmp lower               ; the program's own
keep:   xas
        jsr wait
        jmp answers

        org $140
answers: ing
        comp
        lbi 0,11
        add
        x 0
        inin
        comp
        lbi 0,11
        add
        x 0
        lbi 0,12
        inl                     ; the upper half in the memory, the lower in A
        comp
        lbi 0,11
        add
        x 0
        lbi 0,12
        ld 0
        comp
        lbi 0,11
        add
        x 0
        jmp last                ; so is this

        org $180
wait:   clra
loop:   aisc 1
        jp loop
        ret
