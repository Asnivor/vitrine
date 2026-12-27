; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our own program for the 15IE-00-013, the terminal of the DVK-1 and the DVK-2. For every line of dots it gives the picture
; the place of the 80 characters while the beam is in the margin, and has the rest of the line for a character from the
; computer or a key for it. It knows the characters 7 (beep), 10 (a new line), 12 (the top) and 13 (the start of the
; line), and says that it is ready with a 17.

        cpu ie15
        org 0

; r1 the shown row's place / 16, r2 its lines still to come, r3 the cursor's row, r4 its column
start:  ldi r3,0
        ldi r4,0
        set 0                   ; the picture
        res 1                   ; no cursor
        res 3                   ; the status line
        set 4                   ; the keyboard's Latin half
        set 2                   ; a short beep
        ldn 17
        out 6

blank:  ldi r1,0                ; a line above or below the picture
        ldi r2,10
.margin: if 0
        jmp .margin
        jmp serve
line:   lda r1
        out 2
        clr
        out 3
.margin: if 0
        jmp .margin
        dsz r2                  ; eleven lines to a row, of 80 characters
        jmp serve
        ldi r2,10
        ldn 5
        add r1
        sta r1
serve:  in 1
        ifn minus
        jmp come
        in 11
        ifn minus
        jmp key
rest:   ifn 0                   ; to the end of the line
        jmp rest
        if 2
        jmp line
        jmp blank

key:    in 8                    ; is the line to the computer free?
        ifn minus
        jmp rest
        in 13                   ; the keypad's keys and the arrows come with the top bit
        ldi r6,$80
        and r6
        sta r5
        in 9
        xor r5
        out 6
        out 13
        jmp rest

come:   in 6
        sta r5
        ldi r6,7
        ske r6
        jmp .new
        out 8
        jmp rest
.new:   ldi r6,10
        ske r6
        jmp .top
        ldi r6,5
        lda r3
        add r6
        sta r3
        ldi r4,0
        jmp rest
.top:   ldi r6,12
        ske r6
        jmp .start
        ldi r3,0
        ldi r4,0
        jmp rest
.start: ldi r6,13
        ske r6
        jmp .letter
        ldi r4,0
        jmp rest
.letter: lda r4                 ; the place: r3 * 16 + r4
        ror
        ror
        ror
        ror
        ldi r6,$0F
        and r6
        add r3
        out 2
        lda r4
        rol
        rol
        rol
        rol
        out 3
        lda r5
        out 0
        out 0
        lda r4
        inc
        sta r4
        jmp rest
