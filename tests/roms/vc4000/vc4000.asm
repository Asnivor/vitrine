; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own cartridge for the VC 4000 and its relatives: 4K, of the kind with 1K of RAM at $1800.
;   1  the RAM, and the PVI's own spare bytes
;   2  for ever: four objects in all sizes and colours that move and repeat, over a grid whose widths change and under
;      digits that count; the colours turned over from the first object's end on; every tone, volume and effect
;   3  the interrupts of two frames, counted by what they were for; the objects that met; the keys and the sticks
; What was found is text at $1900. Of the keys it is every one that has been down since the start.
        cpu 2650
EFFECTS equ $1E80
KEYS    equ $1E88
PVI     equ $1F00
SIZES   equ $1FC0
COLOUR1 equ $1FC1
COLOUR2 equ $1FC2
FORM    equ $1FC3
GROUND  equ $1FC6
TONE    equ $1FC7
DIGITS  equ $1FC8
HITS    equ $1FCA
MEETS   equ $1FCB
POTS    equ $1FCC

FRAME   equ $1800
TEMP    equ $1801
SAVED   equ $1802
FLAGS   equ $1803
ENDS    equ $1804               ; interrupts for objects, and for frames
FRAMES  equ $1805
MET     equ $1806
TOUCHED equ $1807
SEEN    equ $1808
STICKS  equ $1810
TEXT    equ $1900
T_PVI   equ 11
T_ENDS  equ 19
T_MET   equ 31
T_KEYS  equ 42
T_STICKS equ 65

        org 0
        bcta un,start
; ---- the interrupts ----
        stra r0,SAVED
        ppsl $10                ; the other registers
        spsl
        stra r0,FLAGS
        tpsu $80
        bctr eq,vertical
        loda r0,HITS            ; an object's end
        strz r1
        iora r0,TOUCHED
        stra r0,TOUCHED
        loda r0,ENDS
        addi r0,1
        stra r0,ENDS
        tmi r1,$08
        bcfr eq,leave
        lodi r0,$20             ; the first one: colours as written from here
        iora r0,FRAME
        stra r0,EFFECTS
        bctr un,leave
vertical: loda r0,MEETS
        iora r0,MET
        stra r0,MET
        loda r0,HITS
        iora r0,TOUCHED
        stra r0,TOUCHED
        loda r0,FRAMES
        addi r0,1
        stra r0,FRAMES
leave:  loda r0,FLAGS
        strz r1
        lpsl
        loda r0,SAVED
        andi r1,$C0             ; the condition as it was
        cpsl $10
        rete un

; ---- the memory ----
start:  ppsu $20
        cpsl $FF
        ppsl $02
        eorz r0
        stra r0,EFFECTS
        lodi r3,0               ; faults
        lodi r1,0
fill:   lodz r1
        eori r0,$55
        stra r0,$1800,r1
        eori r0,$11
        stra r0,$1900,r1
        eori r0,$22
        stra r0,$1A00,r1
        eori r0,$44
        stra r0,$1B00,r1
        birr r1,fill
check:  lodz r1
        eori r0,$55
        coma r0,$1800,r1
        bcfr eq,bad
        eori r0,$11
        coma r0,$1900,r1
        bcfr eq,bad
        eori r0,$22
        coma r0,$1A00,r1
        bcfr eq,bad
        eori r0,$44
        coma r0,$1B00,r1
        bctr eq,next
bad:    lodi r3,1
next:   birr r1,check
        eorz r0
clear:  stra r0,$1800,r1
        birr r1,clear
        lodi r1,T_STICKS+8
text:   loda r0,message,r1-
        stra r0,TEXT,r1
        brnr r1,text
        lodz r3
        bctr eq,scratch
        lodi r0,'X'
        stra r0,TEXT+4

scratch: lodi r1,$20            ; 32 bytes after the fourth object
put:    lodz r1
        eori r0,$A5
        stra r0,PVI+$4D,r1
        bdrr r1,put
        lodi r1,$20
get:    lodz r1
        eori r0,$A5
        coma r0,PVI+$4D,r1
        bcfr eq,wrong
        bdrr r1,get
        bctr un,show
wrong:  lodi r0,'X'
        stra r0,TEXT+T_PVI

; ---- the picture ----
show:   lodi r1,$4E
object: loda r0,objects,r1-
        stra r0,PVI,r1
        brnr r1,object
        lodi r1,40
bars:   lodz r1
        eori r0,$96
        stra r0,PVI+$7F,r1
        bdrr r1,bars
        lodi r1,5
width:  loda r0,widths,r1-
        stra r0,PVI+$A8,r1
        brnr r1,width
        cpsu $20                ; interrupts from here on

frame:  loda r0,FRAMES          ; until the next vertical reset
wait:   coma r0,FRAMES
        bctr eq,wait
        loda r1,FRAME
        addi r1,1
        stra r1,FRAME
        stra r1,EFFECTS         ; volume, sounds and the colours' way go round in 256 frames
        stra r1,TONE
        stra r1,PVI+$0A         ; each object moves its own way
        stra r1,PVI+$2C
        lodz r1
        eori r0,$FF
        stra r0,PVI+$1A
        stra r0,PVI+$4B
        lodz r1
        rrr r0
        rrr r0
        rrr r0
        stra r0,SIZES
        stra r0,COLOUR1
        eori r0,$2B
        stra r0,COLOUR2
        lodz r1
        rrr r0
        rrr r0
        rrr r0
        rrr r0
        rrr r0
        stra r0,FORM
        lodz r1
        iori r0,$08
        stra r0,GROUND
        lodz r1
        stra r0,DIGITS
        dar r0
        stra r0,DIGITS+1

        tmi r1,$01              ; the sticks, a way in each frame
        bctr eq,down
        loda r0,POTS
        stra r0,STICKS
        loda r0,POTS+1
        stra r0,STICKS+2
        ppsu $40
        bctr un,keys
down:   loda r0,POTS
        stra r0,STICKS+1
        loda r0,POTS+1
        stra r0,STICKS+3
        cpsu $40

keys:   lodi r2,7
column: loda r0,KEYS,r2-
        andi r0,$F0
        iora r0,SEEN,r2
        stra r0,SEEN,r2
        brnr r2,column
        bsta un,tell
        bcta un,frame

; ---- the text ----
tell:   loda r0,FRAME
        comi r0,8               ; the counts are of two frames
        bctr eq,begin
        comi r0,10
        bcfr eq,others
        lodi r3,T_ENDS
        loda r0,ENDS
        bsta un,hex
        loda r0,FRAMES
        bsta un,hex
        bctr un,others
begin:  eorz r0
        stra r0,ENDS
        stra r0,FRAMES
others: lodi r3,T_MET
        loda r0,TOUCHED
        bsta un,hex
        loda r0,MET
        bsta un,hex
        lodi r3,T_KEYS
        lodi r2,0
key:    loda r0,SEEN,r2
        bsta un,hex
        addi r2,1
        comi r2,7
        bcfr eq,key
        lodi r3,T_STICKS
        lodi r2,0
stick:  loda r0,STICKS,r2
        bsta un,hex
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
        bstr un,one
        loda r0,TEMP
one:    andi r0,$0F
        strz r1
        loda r0,figures,r1
        stra r0,TEXT,r3
        addi r3,1
        retc un

figures: db "0123456789ABCDEF"
message: db "RAM OK PVI OK ENDS ....  TOUCH ....  KEYS                 STICKS "
        db "         "
widths: db $00,$49,$D2,$24,$FF
objects: db $FF,$81,$BD,$A5,$A5,$A5,$A5,$BD,$81,$FF,0,60,0,5,0,0
        db $18,$3C,$7E,$FF,$DB,$FF,$7E,$24,$42,$81,0,90,30,20,0,0
        db $80,$C0,$E0,$F0,$F8,$F8,$F0,$E0,$C0,$80,100,130,0,$FF,0,0
        db 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0
        db $AA,$55,$AA,$55,$AA,$55,$AA,$55,$AA,$55,40,0,60,40
