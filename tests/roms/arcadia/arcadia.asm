; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own cartridge for the Arcadia 2001 and its relatives: 8K, whose second half is at $2000.
;   1  the memory, the second half, and what the 2637's registers give back
;   2  for ever: every character in every colour, rows of blocks, the program's own characters, four objects that move
;      apart and together. The picture's place, sizes and ways of colouring change every few frames, the pitch, volume
;      and noise with each one, and FLAG is up for a part of some pictures
;   3  the keys, the sticks and the collisions
; What was found is text at $1AD0. Of the keys it is every one that has been down since the start.
        cpu 2650
UPPER   equ $1800
PLACES  equ $18F0
TOP     equ $18FC
PITCH   equ $18FD
VOLUME  equ $18FE
FETCHES equ $18FF
KEYS    equ $1900
SHAPES  equ $1980
MODE    equ $19F8
GROUND  equ $19F9
COLOUR2 equ $19FA
COLOUR1 equ $19FB
HITS    equ $19FC
MEETS   equ $19FD
POTS    equ $19FE
LOWER   equ $1A00

FRAME   equ $18D0
TEMP    equ $18D1
PTR     equ $18D2               ; two bytes
MET     equ $18D4
TOUCHED equ $18D5
SEEN    equ $18D6               ; nine columns
STICKS  equ $18E0               ; four values
TEXT    equ $1AD0
T_PAGE  equ 12
T_KEYS  equ 17
T_HITS  equ 28
T_STICKS equ 33

        org 0
        bcta un,start
        retc un                 ; an interrupt's, of which there are none

start:  ppsu $20
        cpsu $40
        cpsl $FF
        ppsl $02
        eorz r0
        stra r0,VOLUME
        lodi r3,0               ; faults
        lodi r1,0               ; all of the lower part, and the upper one's first 240
fill:   lodz r1
        eori r0,$55
        stra r0,LOWER,r1
        eori r0,$33
        comi r1,$F0
        bcfr lt,over
        stra r0,UPPER,r1
over:   birr r1,fill
check:  lodz r1
        eori r0,$55
        coma r0,LOWER,r1
        bcfr eq,bad
        eori r0,$33
        comi r1,$F0
        bcfr lt,next
        coma r0,UPPER,r1
        bctr eq,next
bad:    lodi r3,1
next:   birr r1,check
        eorz r0
clear:  stra r0,LOWER,r1
        birr r1,clear
        lodi r1,$F0
wipe:   stra r0,UPPER-1,r1
        bdrr r1,wipe
        lodi r1,T_STICKS+8
text:   loda r0,message,r1-
        stra r0,TEXT,r1
        brnr r1,text
        lodz r3
        bctr eq,page
        lodi r0,'X'
        stra r0,TEXT+4

page:   lodi r0,$20             ; the second half's first four bytes
        stra r0,PTR
        eorz r0
        stra r0,PTR+1
        lodi r1,4
letter: loda r0,*PTR,r1-
        coma r0,word,r1
        bcfr eq,none
        brnr r1,letter
        bctr un,show
none:   lodi r0,'X'
        stra r0,TEXT+T_PAGE

; ---- the picture ----
show:   lodi r1,0
glyph:  lodz r1                 ; the upper part: 208 characters, all of them in three colours and a bit
        stra r0,UPPER,r1
        addi r1,1
        comi r1,208
        bcfr eq,glyph
        lodi r1,0
lower:  lodz r1
        eori r0,$2D
        stra r0,LOWER,r1
        addi r1,1
        comi r1,208
        bcfr eq,lower
        lodi r0,$C0             ; two rows of blocks, and one of letters where the chip is set to blocks
        stra r0,UPPER+$40
        stra r0,LOWER+$20
        lodi r0,$40
        stra r0,UPPER+$90
        lodi r1,64
shape:  loda r0,shapes,r1-
        stra r0,SHAPES,r1
        brnr r1,shape
        lodi r1,8
place:  loda r0,places,r1-
        stra r0,PLACES,r1
        brnr r1,place
        lodi r0,$FF
        stra r0,MET
        stra r0,TOUCHED

frame:  tpsu $80                ; until the vertical reset is over
        bctr eq,frame
wait:   loda r0,FETCHES         ; FLAG from the sixth row on, in every other sixteen frames
        comi r0,$F5
        bcfr eq,later
        loda r0,FRAME
        andi r0,$10
        bctr eq,later
        ppsu $40
later:  tpsu $80
        bcfr eq,wait
        cpsu $40

        loda r0,HITS            ; reading them clears them
        anda r0,TOUCHED
        stra r0,TOUCHED
        loda r0,MEETS
        anda r0,MET
        stra r0,MET
        loda r1,FRAME
        tmi r1,$01              ; the sticks: what the last picture was told to measure
        bctr eq,across
        loda r0,POTS
        stra r0,STICKS+3
        loda r0,POTS+1
        stra r0,STICKS+1
        bctr un,moved
across: loda r0,POTS
        stra r0,STICKS+2
        loda r0,POTS+1
        stra r0,STICKS
moved:  addi r1,1
        stra r1,FRAME
        stra r1,PLACES+1        ; each object its own way
        stra r1,PLACES+4
        lodz r1
        eori r0,$FF
        stra r0,PLACES+2
        stra r0,PLACES+7
        lodz r1
        stra r0,VOLUME          ; all volumes, tone and noise, and the row's shift
        andi r0,$1F             ; a pitch in each frame
        addi r0,2
        stra r0,PITCH
        lodz r1
        tmi r1,$40
        bcfr eq,plain
        loda r0,PITCH
        iori r0,$80             ; two grounds
        stra r0,PITCH
plain:  lodz r1
        rrr r0
        rrr r0
        andi r0,$3F
        eori r0,$15
        stra r0,COLOUR1
        eori r0,$3F
        iori r0,$80
        stra r0,COLOUR2
        lodz r1                 ; the lines above it: 8 to 23
        andi r0,$0F
        eori r0,$F7
        stra r0,TOP
        lodz r1                 ; 32 frames each: 26 rows, 13 tall ones, blocks, 26 again
        rrr r0
        rrr r0
        rrr r0
        rrr r0
        rrr r0
        andi r0,3
        strz r2
        loda r0,modes,r2
        stra r0,MODE
        loda r0,grounds,r2
        strz r3
        lodz r1
        andi r0,1               ; which way to measure next
        bctr eq,down
        iori r3,$40
down:   stra r3,GROUND

        lodi r2,9
column: loda r0,KEYS,r2-
        andi r0,$0F
        iora r0,SEEN,r2
        stra r0,SEEN,r2
        brnr r2,column
        bsta un,tell
        bcta un,frame

; ---- the text ----
tell:   lodi r3,T_KEYS
        lodi r2,0
key:    loda r0,SEEN,r2
        bstr un,digit
        addi r2,1
        comi r2,9
        bcfr eq,key
        lodi r3,T_HITS
        loda r0,TOUCHED
        bstr un,hex
        loda r0,MET
        bstr un,hex
        lodi r3,T_STICKS
        lodi r2,0
stick:  loda r0,STICKS,r2
        bstr un,hex
        addi r2,1
        comi r2,4
        bcfr eq,stick
        retc un

; R0 as two characters at TEXT+R3, which moves on
hex:    stra r0,TEMP
        rrr r0
        rrr r0
        rrr r0
        rrr r0
        bstr un,digit
        loda r0,TEMP
digit:  andi r0,$0F
        strz r1
        loda r0,figures,r1
        stra r0,TEXT,r3
        addi r3,1
        retc un

figures: db "0123456789ABCDEF"
message: db "RAM OK PAGE OK K           H....S        "
word:   db "PAGE"
modes:  db $40,$00,$C0,$6A
grounds: db $87,$0E,$8E,$99
shapes: db $FF,$81,$81,$99,$99,$81,$81,$FF
        db $18,$3C,$7E,$FF,$FF,$7E,$3C,$18
        db $80,$C0,$E0,$F0,$F8,$FC,$FE,$FF
        db $AA,$55,$AA,$55,$AA,$55,$AA,$55
        db $01,$02,$04,$08,$10,$20,$40,$80
        db $FF,$00,$FF,$00,$FF,$00,$FF,$00
        db $3C,$42,$A5,$81,$A5,$99,$42,$3C
        db $0F,$0F,$0F,$0F,$F0,$F0,$F0,$F0
places: db $D0,50,$C0,120,$90,60,$88,140

        org $1000               ; $2000 in the machine
        db "PAGE"
        ds 4092,$FF
