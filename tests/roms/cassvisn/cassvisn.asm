; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own cartridge for the Cassette Vision. It tries the uPD777's sums, skips and calls, says CPU GOOD or CPU FAIL
; at the top (and GOOD or FAIL as text at the end of the memory), and then draws for ever: a sign for each key that is held,
; a bar whose top is where the first dial stands, a wide character along the bottom, a light spot for the gun, and a tone
; while Start is held.
;   python tools/testrom/asm.py tests/roms/cassvisn/cassvisn.asm tests/roms/cassvisn/cassvisn.bin --size 1920 --scattered
        cpu upd777

; Places in the memory, by H: 0 to 7 the upper line of text, 12 to 16 the keys' signs, 19 the bar, 20 the wide one,
; 21 the spot. 25 the row, 26 the result as text, 27 the keys of two strobes, 28 for the tests.
LINE    equ 0
SIGNS   equ 12
BAR     equ 19
WIDE    equ 20
SPOT    equ 21
ROW     equ 25
RESULT  equ 26
KEYS    equ 27
WORK    equ 28

        org $000
        nop
        lhl WORK,0              ; 7Fh + 1 is 0 and skips
        ldm $7F
        adm 1,0
        jp fail
        skm 1                   ; 0 is less than 1
        jp fail
        ldm 3                   ; 3 - 4 borrows
        sbm 4,1
        jp fail
        mov a1,h,0
        ldk a2,WORK
        ske a1,a2,0
        jp fail
        ldk a1,$55
        ldk a2,$2A
        add a1,a2,0             ; a sum in a register never skips
        jp .added
        jp fail
.added: lhl WORK,0
        mov m,a1,0
        ldk a2,$7F
        ske m,a2,0
        jp fail
        ldk a1,$2A
        and a2,a1,0
        skne a2,a1,0
        jp .same
        jp fail
.same:  sub a2,a1,0             ; nothing is left, and no borrow
        jp .nought
        jp fail
.nought: sub a2,a1,0            ; now there is
        jp fail
        or a1,a2,0              ; 2Ah and 56h
        ldk a2,$7E
        ske a1,a2,0
        jp fail
        ldk a1,6
        shr a1,0
        ldk a2,3
        ske a1,a2,0
        jp fail
        lhl 5,2                 ; the second pair of H and L
        xch
        lhl WORK,0
        xch
        mov a1,h,0
        ldk a2,5
        ske a1,a2,0
        jp fail
        lhl 2,0                 ; H - 3 borrows
        deh 3
        jp fail
        ldk a1,0
        js one                  ; three calls deep
        ldk a2,7
        ske a1,a2,0
        jp fail
        js skips
        jp fail
        ldk a1,1                ; four registers to memory and back
        ldk a2,2
        ldk a3,3
        ldk a4,4
        lhl WORK,0
        sth
        ldk a1,0
        ldk a4,0
        ldh
        lhl WORK,3
        skm 4
        jp .four
        jp fail
.four:  ldk a2,1
        ske a1,a2,0
        jp fail
        jp good

one:    js two
        ldk a2,4
        or a1,a2,0
        ret
two:    js three
        ldk a2,2
        or a1,a2,0
        ret
three:  ldk a2,1
        or a1,a2,0
        ret
skips:  rets

        org $080
fail:   letter a1,"F"
        letter a2,"A"
        letter a3,"I"
        letter a4,"L"
        lhl WORK,0
        sth
        ldk a1,'F'
        ldk a2,'A'
        ldk a3,'I'
        ldk a4,'L'
        jp write
good:   letter a1,"G"
        letter a2,"O"
        letter a3,"O"
        letter a4,"D"
        lhl WORK,0
        sth
        ldk a1,'G'
        ldk a2,'O'
        ldk a3,'O'
        ldk a4,'D'
write:  lhl RESULT,0
        sth
        ldk a1,2                ; the picture's ground
        tone 2,a1
; A sprite: 2 * its row + 1, its column, the character, 2 * the colour
        ldk a1,2*8+1
        ldk a2,14
        ldk a4,2*0
        lhl LINE,0
        letter a3,"C"
        sth
        inh 1
        ldk a2,21
        letter a3,"P"
        sth
        inh 1
        ldk a2,28
        letter a3,"U"
        sth
        inh 1
        jp letters

        org $100
letters: ldk a2,42              ; the four letters of the result
        lhl WORK,0
        mov a1,m,1
        js place
        lhl LINE+3,0
        sth
        ldk a2,49
        lhl WORK,1
        mov a1,m,1
        js place
        lhl LINE+4,0
        sth
        ldk a2,56
        lhl WORK,2
        mov a1,m,1
        js place
        lhl LINE+5,0
        sth
        ldk a2,63
        lhl WORK,3
        mov a1,m,1
        js place
        lhl LINE+6,0
        sth
        jp signs

        org $180
signs:  ldk a1,2*22+1
        ldk a4,0
        lhl SIGNS,0
        ldk a2,14
        letter a3,"S"
        sth
        inh 1
        ldk a2,22
        letter a3,"L"
        sth
        inh 1
        ldk a2,30
        letter a3,"R"
        sth
        inh 1
        ldk a2,38
        letter a3,"A"
        sth
        inh 1
        ldk a2,46
        letter a3,"B"
        sth
        lhl BAR,0
        ldk a1,0*2+1
        ldk a2,76
        ldk a3,$50
        ldk a4,2*4
        sth
        inh 1
        ldk a1,50*2+1
        ldk a2,14
        ldk a3,$70
        ldk a4,2*3
        sth
        inh 1
        ldk a1,36*2+1
        ldk a2,38
        ldk a3,$51
        ldk a4,2*7
        sth
        jp frame

        org $200
; ---- the picture, a row at a time ----
frame:  vbl
        jp .shown
        jp frame
.shown: lhl ROW,0
        ldm 0
row:    lhl BAR,0
        pd 0                    ; from where the first dial's input falls
        nrm
        lhl ROW,0
        skm 8                   ; skips above the text
        jp .a
        jp next
.a:     skm 15
        jp .b
        jp text
.b:     skm 22
        jp .c
        jp next
.c:     skm 29
        jp .d
        jp keys
.d:     skm 36
        jp .e
        jp next
.e:     skm 43
        jp .f
        jp spot
.f:     skm 50
        jp .g
        jp next
.g:     skm 57
        jp next
        lhl WIDE,0
        nrm
        jp next
spot:   lhl SPOT,0
        nrm
        jp next
text:   lhl LINE,0
        nrm
        inh 1
        nrm
        inh 1
        nrm
        inh 1
        nrm
        inh 1
        nrm
        inh 1
        nrm
        inh 1
        nrm
        jp next
keys:   lhl SIGNS,0
        nrm
        inh 1
        nrm
        inh 1
        nrm
        inh 1
        nrm
        inh 1
        nrm
next:   hbl                     ; to the end of the row's first line, and then to the next row
        jp .rest
        jp next
.rest:  hbl
        jp .rest
        lhl ROW,0
        adm 1,0
        skm 60
        jp look
        jp row

; ---- the keys, while nothing is shown ----
        org $280
look:   stb1
        stb1
        stb1
        stb0                    ; only D1 is low
        lhl KEYS,0
        set kie,0
        ldm 0
        set none,0
        stb1
        stb1
        stb0
        stb1                    ; only D2
        lhl KEYS,1
        set kie,0
        ldm 0
        set none,0
        ldk a2,2*2              ; Start
        lhl KEYS,0
        ldk a1,$01
        sknz m,a1,0
        ldk a2,0
        lhl SIGNS,3
        mov m,a2,0
        ldk a2,2*2              ; to the left, to the right
        lhl KEYS,0
        ldk a1,$02
        sknz m,a1,0
        ldk a2,0
        lhl SIGNS+1,3
        mov m,a2,0
        ldk a2,2*2
        lhl KEYS,0
        ldk a1,$04
        sknz m,a1,0
        ldk a2,0
        lhl SIGNS+2,3
        mov m,a2,0
        ldk a2,2*2              ; the push buttons 4 and 2, and 3 and 1
        lhl KEYS,1
        ldk a1,$20
        sknz m,a1,0
        ldk a2,0
        lhl SIGNS+3,3
        mov m,a2,0
        ldk a2,2*2
        lhl KEYS,1
        ldk a1,$40
        sknz m,a1,0
        ldk a2,0
        lhl SIGNS+4,3
        mov m,a2,0
        lhl KEYS,0              ; Start's tone
        ldk a1,$01
        ldk a2,18
        sknz m,a1,0
        ldk a2,0
        tone 0,a2
        jp frame

        org $300
; A letter whose number is in A1, into the third register, by way of the memory
place:  lhl 29,2
        mov m,a1,0
        lhl 29,0
        ldm 2*8+1
        lhl 29,3
        ldm 0
        lhl 29,1
        mov m,a2,0
        lhl 29,0
        ldh
        ret
