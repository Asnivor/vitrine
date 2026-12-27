; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; A program for the TV Games Computer as a .tvc file: a 2, where it goes, where it starts, and its bytes. It is long
; enough to reach the PVI's spare bytes and grid, checks what came there, and writes to the text at $0840.
        cpu 2650
TEXT    equ $0840
PVI     equ $1F00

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
        stra r0,TEXT,r1
        brnr r1,good
        lodi r0,$1A
        stra r0,PVI+$C6
idle:   bctr un,idle
bad:    lodi r1,7
more:   loda r0,word_bad,r1-
        stra r0,TEXT,r1
        brnr r1,more
stop:   bctr un,stop
word_good: db "PROGRAM"
word_bad: db "BAD PVI"

        org $1F50
        db "ABCDEFGHIJKLMNOP"
        ds $20,0
        db $C3,$C3,$00,$00,$C3,$C3,$FF,$FF,$81,$81,$18,$18,$81,$81,$FF,$FF
        db $C3,$C3,$00,$00,$C3,$C3,$FF,$FF,$81,$81,$18,$18,$81,$81,$FF,$FF
        db $C3,$C3,$00,$00,$C3,$C3,$FF,$FF
        db $FF,$FF,$FF,$FF,$FF
