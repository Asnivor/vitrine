; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Champion 2711, in the place of its 2K words. It tests the RAM, which is the picture as
; well, and some of the processor's sums. Then it shows every character on the left, and every card, a block and some
; characters on the table, plays the three tones, and calls the cartridge if there is one of ours. Last it watches the
; four buttons, and puts a plus beside each that has been pressed. The RAM has room beyond the picture, where the words
; stand in ASCII, as the console's own characters have other numbers.
; The RAM is eight bits wide, so there is no stack for addresses: say is called with R6, and the rest with R5.
        cpu cp1610
TABLE   equ $48
TONE    equ $96
TEXT    equ $A0
PLACES  equ TABLE+66            ; the names of the buttons
CART    equ $1000

        org $0800
start:  dis
        b ram
        j say                   ; for the cartridge

; ---- the RAM: each byte its own number, and then the opposite ----
ram:    clrr r4
.fill:  movr r4,r0
        mvo@ r0,r4
        cmpi #$100,r4
        bneq .fill
        clrr r4
.read:  movr r4,r1
        mvi@ r4,r0
        cmpr r1,r0
        bneq .bad
        comr r0
        mvo@ r0,r1
        cmpi #$100,r4
        bneq .read
        clrr r4
.again: movr r4,r1
        comr r1
        andi #$FF,r1
        mvi@ r4,r0
        cmpr r1,r0
        bneq .bad
        cmpi #$100,r4
        bneq .again
        mvii #GOOD,r3
        b wipe
.bad:   mvii #FAULT,r3

wipe:   clrr r4
        clrr r0
.zero:  mvo@ r0,r4
        cmpi #TEXT,r4
        bneq .zero
        mvii #' ',r0
.blank: mvo@ r0,r4
        cmpi #$100,r4
        bneq .blank
        movr r3,r4
        mvii #TEXT,r5
        jsr r6,say

; ---- the processor ----
        mvii #FAULTY,r4
        mvii #$7FFF,r1
        addi #1,r1
        gswd r0
        cmpi #$A0A0,r0          ; negative, with an overflow
        bneq .told
        clrr r1
        subi #1,r1
        gswd r0
        cmpi #$8080,r0
        bneq .told
        mvii #$8001,r1
        setc
        rlc r1
        gswd r0
        cmpi #$1010,r0
        bneq .told
        cmpi #3,r1
        bneq .told
        sarc r1,2
        gswd r0
        cmpi #$7070,r0          ; nothing left, and both places that went were ones
        bneq .told
        mvid #$12F4,r2
        swap r2
        cmpi #$F412,r2
        bneq .told
        mvii #TWO,r4            ; an operand of two bytes, by R4
        sdbd
        mvi@ r4,r1
        cmpi #TWO+2,r4
        mvii #FAULTY,r4
        bneq .told
        cmpi #$3456,r1
        bneq .told
        mvii #SOUND,r4
.told:  mvii #TEXT+16,r5
        jsr r6,say

; ---- the picture ----
        clrr r5
        clrr r0
.left:  mvo@ r0,r5
        incr r0
        andi #$3F,r0
        cmpi #TABLE,r5
        bneq .left
        mvii #$40,r0
.cards: mvo@ r0,r5
        incr r0
        cmpi #$80,r0
        bneq .cards
        mvii #$C0,r0
        mvo@ r0,r5
        mvo@ r0,r5
        mvii #NAMES,r4
        jsr r6,say

; ---- the tones ----
        mvii #1,r1
.tone:  mvo r1,TONE
        mvii #4000,r0
.wait:  decr r0
        bneq .wait
        sll r1
        cmpi #8,r1
        bneq .tone
        clrr r1
        mvo r1,TONE

; ---- the cartridge ----
        mvi CART,r0
        cmpi #$2A55,r0
        bneq .none
        jsr r5,CART+1
.none:

; ---- the buttons ----
        mvii #NONE,r4
        mvii #TEXT+48,r5
        jsr r6,say
poll:   bext .yes1,1
.two:   bext .no1,2
.three: bext .yes2,4
.four:  bext .no2,8
        b poll
.yes1:  clrr r1
        jsr r5,mark
        b .two
.no1:   mvii #1,r1
        jsr r5,mark
        b .three
.yes2:  mvii #2,r1
        jsr r5,mark
        b .four
.no2:   mvii #3,r1
        jsr r5,mark
        b poll

; Button R1 has been pressed.
mark:   mvii #TEXT+48,r2
        addr r1,r2
        mvii #'1',r0
        mvo@ r0,r2
        movr r1,r2
        addr r1,r2
        addr r1,r2
        addi #PLACES+2,r2
        mvii #'+'-32,r0
        mvo@ r0,r2
        jr r5

; The words at R4, up to a -1, to R5.
say:    mvi@ r4,r0
        cmpi #$FFFF,r0
        beq .done
        mvo@ r0,r5
        b say
.done:  jr r6

TWO:    dw $FF56,$FF34
NAMES:  dw '1'-32,'Y'-32,0,'1'-32,'N'-32,0,'2'-32,'Y'-32,0,'2'-32,'N'-32,0,-1
GOOD:   db "RAM GOOD"
        dw -1
FAULT:  db "RAM FAULT"
        dw -1
SOUND:  db "CPU GOOD"
        dw -1
FAULTY: db "CPU FAULT"
        dw -1
NONE:   db "0000"
        dw -1
