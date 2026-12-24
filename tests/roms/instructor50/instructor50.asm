; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Instructor 50: 2K in USE's place, $1800 to $1FFF.
;   1  the RAM, from 0 to where it ends, at most 4K
;   2  every segment of every digit by itself, with the user port's lights; FLAG with every second digit
;   3  two HALTs, each until an interrupt, through $0007 in RAM, and loops counted until a third: from the INT key, or
;      from the mains, a 60th of a second later
;   4  the keys, SENS and the switches, for ever; the lights are the switches'
; What was found is text at $0100; the six columns' keys are a figure each. In the end the digits show the loops (four
; of them), how many keys have been seen (two) and the switches (two).
        cpu 2650
VECTOR  equ $0007
PTR     equ $0010
TICKS   equ $0012
TEMP    equ $0013
COUNT   equ $0014
LOOPS   equ $0015
SEEN    equ $0018
SHOWN   equ $0020
TEXT    equ $0100
T_RAM   equ 4
T_PAGES equ 16
T_LOOPS equ 26
T_KEYS  equ 37
T_SENSE equ 50
T_PORT  equ 62
T_DONE  equ 66
USER    equ $07
SEGS    equ $F9
DIGITS  equ $FA
KEYS    equ $FE

        org $1800
        ppsu $20                ; no interrupts
        cpsl $FF
        ppsl $02                ; compare without signs
        lodi r1,0
        lodi r3,0               ; faults
fill:   lodz r1                 ; each page has a pattern of its own, so that a stuck address line shows
        eori r0,$55
        stra r0,$0000,r1
        eori r0,$11
        stra r0,$0100,r1
        birr r1,fill
check:  lodz r1
        eori r0,$55
        coma r0,$0000,r1
        bcfr eq,bad
        eori r0,$11
        coma r0,$0100,r1
        bcfr eq,bad
        lodz r1                 ; and once more with every bit turned over
        eori r0,$AA
        stra r0,$0000,r1
        coma r0,$0000,r1
        bcfr eq,bad
        stra r0,$0100,r1
        coma r0,$0100,r1
        bctr eq,next
bad:    lodi r3,1
next:   birr r1,check

        lodi r1,T_DONE+4
text:   loda r0,message,r1-
        stra r0,TEXT,r1
        brnr r1,text
        lodi r1,$20
        eorz r0
clear:  stra r0,$0010,r1-
        brnr r1,clear
        brnr r3,failed
        bctr un,passed
failed: lodi r1,4
more:   loda r0,word_fail,r1-
        stra r0,TEXT+T_RAM,r1
        brnr r1,more

passed: lodi r2,2               ; and on, a page at a time, to where nothing answers
page:   stra r2,PTR
        lodi r0,$5A
        stra r0,*PTR
        coma r0,*PTR
        bcfr eq,end
        lodi r0,$A5
        stra r0,*PTR
        coma r0,*PTR
        bcfr eq,end
        addi r2,1
        comi r2,$10
        bcfr eq,page
end:    lodz r2
        lodi r1,T_PAGES
        bsta un,hex

        lodi r1,1               ; the leftmost digit
digit:  lodi r2,1
segment: wrte r2,SEGS
        wrte r2,USER
        wrte r1,DIGITS
        lodi r3,8
        bsta un,wait
        rrl r2
        comi r2,1
        bcfr eq,segment
        tpsu $40
        bctr eq,flagged
        ppsu $40
        bctr un,turned
flagged: cpsu $40
turned: rrl r1
        comi r1,1
        bcfr eq,digit
        eorz r0
        wrte r0,DIGITS
        wrte r0,USER

        lodi r1,3               ; BCTA,UN interrupt at 7
place:  loda r0,branch,r1-
        stra r0,VECTOR,r1
        brnr r1,place
        lodi r2,0
        lodi r3,0
        cpsu $20
        halt                    ; one may have been waiting already
        halt                    ; and the next begins the count
count:  birr r2,count
        birr r3,count
        bctr un,count
interrupt: loda r0,TICKS
        addi r0,1
        stra r0,TICKS
        comi r0,3
        bctr eq,counted
        rete un
counted: stra r3,LOOPS          ; the third doesn't return, and leaves interrupts off
        stra r2,LOOPS+1
        lodi r1,T_LOOPS
        lodz r3
        bsta un,hex
        loda r0,LOOPS+1
        bsta un,hex
        lodi r1,4
done:   loda r0,word_done,r1-
        stra r0,TEXT+T_DONE,r1
        brnr r1,done

forever:
        eorz r0
        stra r0,COUNT
        wrte r0,SEGS
        lodi r1,0
        lodi r2,1
column: wrte r2,DIGITS
        rede r0,KEYS
        eori r0,$0F
        andi r0,$0F
        iora r0,SEEN,r1
        stra r0,SEEN,r1
        strz r3
        loda r0,figures,r3
        stra r0,TEXT+T_KEYS,r1
        loda r0,bits,r3
        adda r0,COUNT
        stra r0,COUNT
        rrl r2
        addi r1,1
        comi r1,6
        bcfr eq,column
        tpsu $80
        bcfr eq,nosense
        lodi r0,'1'
        stra r0,TEXT+T_SENSE
nosense: rede r0,USER
        wrte r0,USER
        lodi r1,T_PORT
        bsta un,hex
        lodi r1,0
        loda r0,LOOPS
        bsta un,two
        loda r0,LOOPS+1
        bsta un,two
        loda r0,COUNT
        bsta un,two
        rede r0,USER
        bsta un,two
        lodi r1,0
        lodi r2,1
shown:  eorz r0
        wrte r0,SEGS
        wrte r2,DIGITS
        loda r0,SHOWN,r1
        wrte r0,SEGS
        lodi r3,1
        bsta un,wait
        addi r1,1
        rrl r2
        comi r2,1
        bcfr eq,shown
        bcta un,forever

; R3 times about 1000 clocks
wait:   lodi r0,110
loop:   bdrr r0,loop
        bdrr r3,wait
        retc un

; R0 as two characters at TEXT+R1, which moves on
hex:    stra r0,TEMP
        rrr r0
        rrr r0
        rrr r0
        rrr r0
        bstr un,hex_one
        loda r0,TEMP
hex_one: andi r0,$0F
        strz r3
        loda r0,figures,r3
        stra r0,TEXT,r1
        addi r1,1
        retc un
; R0 as segments at SHOWN+R1, which moves on
two:    stra r0,TEMP
        rrr r0
        rrr r0
        rrr r0
        rrr r0
        bstr un,two_one
        loda r0,TEMP
two_one: andi r0,$0F
        strz r3
        loda r0,shapes,r3
        stra r0,SHOWN,r1
        addi r1,1
        retc un

branch: bcta un,interrupt
figures: db "0123456789ABCDEF"
bits:   db 0,1,1,2,1,2,2,3,1,2,2,3,2,3,3,4
shapes: db $3F,$06,$5B,$4F,$66,$6D,$7D,$07,$7F,$6F,$77,$7C,$39,$5E,$79,$71
word_fail: db "FAIL"
word_done: db "DONE"
message: db "RAM GOOD  PAGES ..  LOOPS ....  KEYS ......  SENS 0  SWITCHES ..      "
