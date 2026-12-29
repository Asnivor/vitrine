; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own stand-in for the monitor of the TV Games Computer:
;   1  the RAM from $0900, a page at a time to where nothing answers, leaving what was there
;   2  a tone to the tape, and what comes back from it
;   3  for ever: the keys and the sticks as text and as the grid's bars, the PVI's tone under the volume of the first
;      sound generator, and six tones of the two
;   4  Plus starts the program whose address is at $08BE, by way of $08BB as the real monitor does
; What was found is text at $0840. Of the keys it is every one that has been down since the start.
        cpu 2650
KEYS    equ $1E88
PVI     equ $1F00
GROUND  equ $1FC6
TONE    equ $1FC7
DIGITS  equ $1FC8
POTS    equ $1FCC
PSG1    equ $1D00
PSG2    equ $1D10
TAPEIN  equ $19BF
TAPEOUT equ $1DFF

PTR     equ $0800
TEMP    equ $0802
FRAME   equ $0803
SEEN    equ $0808
TEXT    equ $0840
T_PAGES equ 6
T_TAPE  equ 15
T_KEYS  equ 23
T_STICKS equ 47
GO      equ $08BB
START   equ $08BE

        org 0
        bcta un,begin
        rete un                 ; the PVI's interrupt, at 3, isn't wanted
begin:  ppsu $20
        cpsl $FF
        ppsl $02
        lodi r1,T_STICKS+8
text:   loda r0,message,r1-
        stra r0,TEXT,r1
        brnr r1,text
        lodi r1,8
        eorz r0
clear:  stra r0,SEEN,r1-
        brnr r1,clear

        stra r0,PTR+1
        lodi r2,$09
page:   stra r2,PTR
        lodi r3,0
byte:   loda r0,*PTR,r3
        strz r1
        eori r0,$FF
        stra r0,*PTR,r3
        coma r0,*PTR,r3
        bcfr eq,end
        lodz r1
        stra r0,*PTR,r3
        birr r3,byte
        addi r2,1
        comi r2,$1C
        bcfr eq,page
end:    lodz r2
        lodi r3,T_PAGES
        bsta un,hex

        lodi r3,0               ; ones among 128 looks at the tape, under a square wave
        lodi r1,128
wave:   lodz r1
        rrr r0
        rrr r0
        rrr r0
        stra r0,TAPEOUT
        loda r0,TAPEIN
        bcfr lt,silent
        addi r3,1
silent: lodi r2,20
pause:  bdrr r2,pause
        bdrr r1,wave
        lodz r3
        lodi r3,T_TAPE
        bsta un,hex

        lodi r1,14              ; the generators
sounds: loda r0,first,r1-
        stra r0,PSG1,r1
        loda r0,second,r1
        stra r0,PSG2,r1
        brnr r1,sounds
        lodi r0,60
        stra r0,TONE
        lodi r0,$FF
        stra r0,DIGITS
        stra r0,DIGITS+1
        lodi r1,$4E
hide:   lodi r0,$FE
        stra r0,PVI,r1-
        brnr r1,hide
        lodi r0,$39
        stra r0,GROUND
        lodi r1,5
width:  lodi r0,$FF
        stra r0,PVI+$A8,r1-
        brnr r1,width

frame:  tpsu $80                ; the vertical reset
        bcfr eq,frame
leave:  tpsu $80
        bctr eq,leave
        loda r0,FRAME
        addi r0,1
        stra r0,FRAME
        rrr r0
        rrr r0
        stra r0,PSG1+14         ; the PVI's volume
        tmi r0,$40              ; a way in 256 frames
        ppsu $40
        bctr eq,across
        cpsu $40
across: loda r0,POTS
        lodi r3,T_STICKS
        bsta un,hex
        loda r0,POTS+1
        bsta un,hex

        lodi r2,7
column: loda r0,KEYS,r2-
        andi r0,$F0
        iora r0,SEEN,r2
        stra r0,SEEN,r2
        strz r1                 ; and a bar of the grid for each column
        lodz r2
        rrl r0
        rrl r0
        strz r3
        lodz r1
        stra r0,PVI+$80,r3
        stra r0,PVI+$82,r3
        brnr r2,column
        lodi r3,T_KEYS
        lodi r2,0
key:    loda r0,SEEN,r2
        bsta un,hex
        addi r2,1
        comi r2,7
        bcfr eq,key
        loda r0,KEYS+1          ; Plus
        tmi r0,$10
        bcfa eq,frame

        lodi r1,3
place:  loda r0,branch,r1-
        stra r0,GO,r1
        brnr r1,place
        bcta un,GO
branch: ppsl 0
        db $1F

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
message: db "PAGES ..  TAPE ..  KEY ..............    STICK ...."
        db "      "
first:  db $FE,$00,$C9,$00,$9F,$00,$08,$78,$0A,$09,$1F,$00,$04,$08
second: db $54,$03,$A6,$02,$38,$02,$00,$38,$0C,$09,$08,$00,$00,$00
