; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Channel F, in the place of its two of 1K. The picture is four bands of rows, each with
; another background, and in each the four colours twice across. Below the middle a line of dots is written faster than
; the console can, which leaves gaps. Three tones follow, each held longer than the first consoles' loudspeaker lasts.
; Then the buttons are read for ever, and each is kept once it has been seen. As a program can't read the picture, its
; words stand in the scratchpad, from register 24 on.
;   the console's four buttons, the right hand's and the left hand's eight, in hexadecimal: 1 = pressed
        cpu f8
CART    equ $0800
TEXT    equ 24
SEEN    equ 16                  ; three registers: the buttons seen so far
; Registers: 0 to 3 a dot's colour, column and row, and scratch; 4 the place in TEXT; 5 to 7 scratch.

        org $0000
        di
; ---- the scratchpad: each byte its own number, then the opposite ----
        lis 0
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
.told:  lis 0                   ; the ports let go of the buttons
        outs 0
        outs 1
        outs 4
        outs 5
        lr is,a
.clear: lis 0                   ; everything but the data counter
        lr s,a
        lr a,is
        inc
        lr is,a
        ci 64
        bnz .clear
        li TEXT
        lr 4,a
        pi say
        li CART/256             ; a cartridge begins with 55h
        lr hu,a
        lis 0
        lr hl,a
        lr dc,h
        lm
        ci $55
        bnz picture
        jmp CART+2

picture: lis 0
        lr 3,a
.row:   lis 0
        lr 2,a
.dot:   lr a,2
        ci 125
        bz .low
        ci 126
        bz .high
        sl 1
        sl 1
        ni $C0
        br .go
.low:   lr a,3                  ; the background: bit 7 clear sets it
        ni $10
        br .pick
.high:  lr a,3
        ni $20
.pick:  li $C0
        bz .go
        lis 0
.go:    lr 1,a
        pi plot
        lr a,2
        inc
        lr 2,a
        ci 128
        bnz .dot
        lr a,3
        inc
        lr 3,a
        ci 64
        bnz .row
        jmp quick

; A dot of colour 1 at column 2, row 3, with the wait that Fairchild's own programs make.
plot:   lr a,1
        outs 1
        lr a,2
        com
        outs 4
        lr a,3
        com
        ni $3F
        outs 5
        li $60
        outs 0
        li $40
        outs 0
        lis 6
.wait:  ai $FF
        bnz .wait
        pop

; The text at DC, which ends with a 0.
say:    lm
        ci 0
        bz .end
        lr 5,a
        lr a,4
        lr is,a
        inc
        lr 4,a
        lr a,5
        lr s,a
        br say
.end:   pop

GOOD:   db "CHANNEL F PAD OK KEYS        ",0
FAULT:  db "CHANNEL F PAD FAULT ",0

        org $0400
; ---- 96 dots on row 40 without the wait ----
quick:  lis 0
        outs 1
        li 40
        com
        ni $3F
        outs 5
        lis 8
        lr 2,a
.dot:   lr a,2
        com
        outs 4
        li $60
        outs 0
        li $40
        outs 0
        lr a,2
        inc
        lr 2,a
        ci 104
        bnz .dot

; ---- the tones, some seven fields each, with silence between ----
        li $40
.tone:  lr 6,a
        outs 5
        li 40
        lr 1,a
        lis 0
        lr 0,a
.hold:  dec 0
        bnz .hold
        dec 1
        bnz .hold
        lis 0
        outs 5
        lis 6
        lr 1,a
.rest:  dec 0
        bnz .rest
        dec 1
        bnz .rest
        lr a,6
        ai $40
        bnz .tone

; ---- the buttons ----
        lis 0
        outs 0
        outs 1
        outs 4
buttons: li SEEN
        lr is,a
        ins 0
        com
        ni $0F
        xs s                    ; what is new, and then or: there is no OR with a register
        lr 5,a
        ins 0
        com
        ni $0F
        ns s
        xs 5
        lr s,a
        li SEEN+1
        lr is,a
        ins 1
        com
        lr 6,a
        ns s
        lr 5,a
        lr a,6
        xs s
        xs 5
        lr s,a
        li SEEN+2
        lr is,a
        ins 4
        com
        lr 6,a
        ns s
        lr 5,a
        lr a,6
        xs s
        xs 5
        lr s,a

        li KEYS
        lr 4,a
        li SEEN
        lr is,a
        lr a,s
        lr 6,a
        pi digit
        li KEYS+2
        lr 4,a
        li SEEN+1
        lr is,a
        lr a,s
        sr 4
        lr 6,a
        pi digit
        li SEEN+1
        lr is,a
        lr a,s
        lr 6,a
        pi digit
        li KEYS+5
        lr 4,a
        li SEEN+2
        lr is,a
        lr a,s
        sr 4
        lr 6,a
        pi digit
        li SEEN+2
        lr is,a
        lr a,s
        lr 6,a
        pi digit
        jmp buttons

KEYS    equ TEXT+22

; The low half of 6 as a digit in the text.
digit:  lr a,4
        lr is,a
        inc
        lr 4,a
        lr a,6
        ni $0F
        ai $F6                  ; 10 and up are letters
        bc .letter
        ai $3A
        br .put
.letter: ai $41
.put:   lr s,a
        pop
