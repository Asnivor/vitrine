; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; A program for the TV Games Computer as a .tvc file: a 2, where it goes, where it starts, and its bytes. It is long
; enough to reach the PVI's spare bytes and grid, checks what came there, writes to the
; text at $0840, and has an explosion and then noise with the tone.
        cpu 2650
TEXT    equ $0840
PVI     equ $1F00
EFFECTS equ $1E80

        org $0AFB
        db $02
        db $0B,$00
        db $0B,$00
        lodi r1,$10             ; the sixteen bytes at $1F50
check:  loda r0,PVI+$50,r1-
        subz r1
        comi r0,$41
        bcfr eq,bad
        brnr r1,check
        lodi r1,7
good:   loda r0,word_good,r1-
        eori r0,$80             ; its own words mustn't be found in the RAM
        stra r0,TEXT,r1
        brnr r1,good
        lodi r0,$1A
        stra r0,PVI+$C6
        lodi r0,$1C
        stra r0,EFFECTS
        lodi r1,0
        lodi r2,30
boom:   bdrr r1,boom
        bdrr r2,boom
        lodi r0,$4C
        stra r0,EFFECTS
idle:   bctr un,idle
bad:    lodi r1,7
more:   loda r0,word_bad,r1-
        eori r0,$80
        stra r0,TEXT,r1
        brnr r1,more
stop:   bctr un,stop
word_good: db 'P'+$80,'R'+$80,'O'+$80,'G'+$80,'R'+$80,'A'+$80,'M'+$80
word_bad: db 'B'+$80,'A'+$80,'D'+$80,' '+$80,'P'+$80,'V'+$80,'I'+$80

        org $1F50
        db "ABCDEFGHIJKLMNOP"
        ds $20,0
        db $C3,$C3,$00,$00,$C3,$C3,$FF,$FF,$81,$81,$18,$18,$81,$81,$FF,$FF
        db $C3,$C3,$00,$00,$C3,$C3,$FF,$FF,$81,$81,$18,$18,$81,$81,$FF,$FF
        db $C3,$C3,$00,$00,$C3,$C3,$FF,$FF
        db $FF,$FF,$FF,$FF,$FF
