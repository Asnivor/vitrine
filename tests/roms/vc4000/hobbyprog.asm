; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; A .tvc for the Hobby Module: a 2, where it goes, where it starts, and the program, which says so at $0990 and makes a
; tone.
        cpu 2650
TEXT    equ $0990
TONE    equ $1FC7
EFFECTS equ $1E80

        org $0A00-5
        db 2
        dwbe body
        dwbe start
body:   db "NOT HERE"
start:  lodi r1,0
        lodi r2,15
copy:   loda r0,words,r1
        eori r0,$80             ; its own words mustn't be found in the memory
        stra r0,TEXT,r1
        addi r1,1
        bdrr r2,copy
        lodi r0,$04
        stra r0,EFFECTS
        lodi r0,40
        stra r0,TONE
stay:   bctr un,stay
words:  db $D0,$D2,$CF,$C7,$D2,$C1,$CD,$A0,$D3,$D4,$C1,$D2,$D4,$C5,$C4 ; PROGRAM STARTED
