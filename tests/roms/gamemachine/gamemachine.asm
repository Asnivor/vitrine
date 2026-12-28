; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own program for VTech's Game Machine and 4 in 1. The registers are tested, and GOOD or FAULT stands from
; register 24 on. The digits show 0 to 9, A and b from the right, each with its point; the one whose line has a key down
; shows the opposite. The timer's interrupt counts, and its count goes through a table of what port 4 gets: the
; capacitors one by one and all together, then the slides; on the hand-held one that is the lamps, and clicks.
        cpu f8
TEXT    equ 24
; Registers: 0 the line, 1 and 2 its bit for ports 0 and 1, 3 the ticks, 4 and 5 scratch, 6 the last key; 8 and J are
; the interrupt's.

        org $0000
        di
        jmp start

        org $0020               ; the timer's interrupt
        lr 8,a
        lr j,w
        lr a,3
        inc
        lr 3,a
        lr w,j
        lr a,8
        ei
        pop

start:  lis 0                   ; each register its own number, then the opposite
        lr is,a
.pad:   lr a,is
        lr s,a
        inc
        lr is,a
        ci 64
        bnz .pad
.check: lr a,is
        xs s
        bnz .bad
        lr a,is
        com
        lr s,a
        lr a,is
        com
        xs s
        bnz .bad
        lr a,is
        inc
        lr is,a
        ci 64
        bnz .check
        dci GOOD
        br .told
.bad:   dci FAULT
.told:  lis 0
        lr is,a
.clear: lis 0
        lr s,a
        lr a,is
        inc
        lr is,a
        ci 64
        bnz .clear
        li TEXT
        lr is,a
.word:  lm
        ci 0
        bz .said
        lr i,a
        br .word

.said:  li 210                  ; 50 times a second at 2.1 MHz: by 200, 210 times
        outs 7
        li $EA
        outs 6
        ei
all:    lis 0
        lr 0,a
        lr 1,a
        li $10
        lr 2,a
line:   lis 0
        outs 5
        lr a,1
        outs 0
        lr a,2
        outs 1
        dci DIGITS
        lr a,0
        adc
        lm
        lr 5,a
        ins 1
        ni $0C
        bz .show
        sl 1
        sl 1
        as 0
        lr 6,a
        lr a,5
        com
        lr 5,a
.show:  lr a,5
        outs 5
        li 40
        lr 4,a
.wait:  dec 4
        bnz .wait
        lr a,1                  ; the next line
        sl 1
        lr 1,a
        lr a,2
        ci $80
        bnz .same
        lis 1
        lr 1,a
.same:  lr a,2
        sl 1
        lr 2,a
        lr a,0
        inc
        lr 0,a
        ci 12
        bnz line
        dci SOUNDS
        lr a,3
        sr 1
        sr 1
        ni 15
        adc
        lm
        outs 4
        br all

DIGITS: db %11111101,%01100001,%11011011,%11110011,%01100111,%10110111 ; a at the top, the point last
        db %10111111,%11100001,%11111111,%11110111,%11101111,%00111111
SOUNDS: db $04,$08,$10,$20,$40,$7C,$01,$88
        db $08,$0A,$8A,$8A,$8A,$0A,$0A,$01
GOOD:   db "GOOD",0
FAULT:  db "FAULT",0
