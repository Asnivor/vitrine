; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; What both programs share: the chip's set-up, the letters, and where things are.

LOG equ $C000                           ; the text again
PICTURE equ $8000
CURSOR equ $FC00                        ; words: where the next line of text goes in the picture
LOGGED equ $FC02                        ; and in the copy
TICKS equ $FC04                         ; the timer's interrupts
FAULTS equ $FC06

; Stack, ports, the first timer's tone with 1.95 kHz, 100 ticks in a second, and an empty picture.
set_up:
        mov.b #$47, r0l
        mov.b r0l, @$FFB5:8             ; port 4: the cartridge's line
        mov.b #$00, r0l
        mov.b r0l, @$FFB7:8
        mov.b #$F8, r0l
        mov.b r0l, @$FFB8:8
        mov.b #$FF, r0l
        mov.b r0l, @$FFB9:8             ; port 6: the pen's films
        mov.b #$FB, r0l
        mov.b r0l, @$FFC3:8             ; the timers' faster clocks
        mov.b #$13, r0l
        mov.b r0l, @$FFC8:8
        mov.b #$05, r0l
        mov.b r0l, @$FFC9:8             ; no tone yet
        mov.b #$07, r0l
        mov.b r0l, @$FFCA:8
        mov.b #$0F, r0l
        mov.b r0l, @$FFCB:8
        mov.b #$02, r0l
        mov.b r0l, @$FF96:8             ; a count of 32 states
        mov.w #2499, r0
        mov.w r0, @$FF94
        mov.b #$01, r0l
        mov.b r0l, @$FF91:8
        mov.b #$08, r0l
        mov.b r0l, @$FF90:8
        sub.w r0, r0
        mov.w r0, @TICKS
        mov.w r0, @FAULTS
        mov.w #LOG, r1
        mov.w r1, @LOGGED
        mov.w #PICTURE+20*8+1, r1
        mov.w r1, @CURSOR
        mov.w #PICTURE, r1
        mov.w #1200, r2
.clear:
        mov.w r0, @r1
        adds #2, r1
        subs #1, r2
        mov.w r2, r2
        bne .clear
        rts

tick:
        push r0
        mov.b @$FF91:8, r0l
        mov.b #$01, r0l
        mov.b r0l, @$FF91:8
        mov.w @TICKS, r0
        adds #1, r0
        mov.w r0, @TICKS
        pop r0
        rte

; The text at r1, up to a nought, on a line of its own.
print:
        push r5
        push r6
        mov.w @CURSOR, r2
        mov.w @LOGGED, r3
.next:
        mov.b @r1+, r0l
        beq .end
        mov.b r0l, @r3
        adds #1, r3
        add.b #-32, r0l
        mov.b #8, r0h
        mulxu r0h, r0
        mov.w #font, r5
        add.w r0, r5
        mov.w r2, r6
        mov.b #8, r4h
.row:
        mov.b @r5+, r0l
        mov.b r0l, @r6
        mov.w #20, r0
        add.w r0, r6
        dec r4h
        bne .row
        adds #1, r2
        bra .next
.end:
        mov.b #32, r0l
        mov.b r0l, @r3
        adds #1, r3
        mov.w r3, @LOGGED
        mov.w @CURSOR, r2
        mov.w #200, r0
        add.w r0, r2
        mov.w r2, @CURSOR
        pop r6
        pop r5
        rts

; One of two texts, r1 without faults and r2 with them.
verdict:
        mov.w @FAULTS, r0
        beq .good
        mov.w r2, r1
.good:
        sub.w r0, r0
        mov.w r0, @FAULTS
        jmp print

fault:
        push r0
        mov.w @FAULTS, r0
        adds #1, r0
        mov.w r0, @FAULTS
        pop r0
        rts

; r0 ticks.
wait:
        mov.w @TICKS, r1
        add.w r0, r1
.more:
        mov.w @TICKS, r0
        cmp.w r1, r0
        bne .more
        rts

        include "../common/font.asm"
