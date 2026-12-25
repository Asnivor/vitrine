; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; A TMS9918 family's chip for the test ROMs of the TMS9900's and TMS9995's machines: its memory, a screen of 32 columns at
; CELLS (1800h), the four modes, five sprites on a line. VDATA and VCTRL are its ports to write, VREAD and VSTATUS to read.
; The machine has our letters at `letters` and R10 is a stack.
SPRITES equ $1B00

; the 16K: the faults into R5
videotest: mov r11,r9
        clr r5
        clr r1
        bl @seek
        li r0,$5A00
        li r3,$4000
.fill:  movb r0,@VDATA
        ai r0,$1D00
        jno .even
        ai r0,$0300             ; a step more now and then, so that no two halves are the same
.even:  dec r3
        jne .fill
        clr r1
        bl @seekread
        li r0,$5A00
        li r3,$4000
.check: movb @VREAD,r4
        cb r4,r0
        jeq .right
        inc r5
.right: ai r0,$1D00
        jno .even2
        ai r0,$0300
.even2: dec r3
        jne .check
        b *r9

; all of it clear but for the letters, the spaces, the colours and a sprite's shape, and the mode with 32 columns
videostart: mov r11,r9
        clr r1
        bl @seek
        li r3,$4000
        clr r0
.clear: movb r0,@VDATA
        dec r3
        jne .clear
        li r1,$0100
        bl @seek
        li r1,letters
        li r3,512
.font:  movb *r1+,@VDATA
        dec r3
        jne .font
        li r1,CELLS
        bl @seek
        li r0,$2000
        li r3,768
.space: movb r0,@VDATA
        dec r3
        jne .space
        li r1,$2000             ; white on blue
        bl @seek
        li r0,$F400
        li r3,32
.colour: movb r0,@VDATA
        dec r3
        jne .colour
        li r1,$3800
        bl @seek
        li r0,$FF00
        li r3,8
.shape: movb r0,@VDATA
        dec r3
        jne .shape
        li r1,graphics1
        bl @mode
        b *r9

; five sprites on a line, of which two touch, and the status after them into R0
spritetest: mov r11,r9
        li r1,SPRITES
        bl @seek
        li r1,.five
        li r3,24
.sprite: movb *r1+,@VDATA
        dec r3
        jne .sprite
        bl @nextframe
        li r3,8000              ; more than a frame without a look, which would clear the status
.apart: dec r3
        jne .apart
        clr r0
        movb @VSTATUS,r0
        b *r9
.five:  db 120,16,0,8, 120,20,0,10, 120,60,0,2, 120,100,0,13, 120,140,0,9, 208,0,0,0

; the other modes, for a while each: 40 columns, blocks, and a colour for every eight dots
modes:  mov r11,r9
        li r1,text
        bl @mode
        li r3,20
        bl @wait
        li r1,multicolour
        bl @mode
        li r3,20
        bl @wait
        li r1,$2020
        bl @seek
        li r3,$1800-32
        li r0,$F400
.tint:  movb r0,@VDATA
        ai r0,$0101
        dec r3
        jne .tint
        li r1,graphics2
        bl @mode
        li r3,20
        bl @wait
        li r1,graphics1
        bl @mode
        b *r9

; the eight registers, from R1
mode:   li r2,$8000
.set:   movb *r1+,@VCTRL
        movb r2,@VCTRL
        ai r2,$0100
        ci r2,$8800
        jne .set
        rt
graphics1: db $00,$C0,$06,$80,$00,$36,$07,$F4
text:   db $00,$D0,$06,$80,$00,$36,$07,$F4
multicolour: db $00,$C8,$06,$80,$00,$36,$07,$F1
graphics2: db $02,$C0,$06,$FF,$03,$36,$07,$F4

seek:   ori r1,$4000
seekread: swpb r1
        movb r1,@VCTRL
        swpb r1
        movb r1,@VCTRL
        rt

nextframe: li r3,1
; the ends of R3 frames; the flag of one that ended before is cleared first. Without the empty instruction a turn is 36 dots on the
; TI-99/8, a frame is a whole number of them, and every look can come in the dot that loses the flag.
wait:   movb @VSTATUS,r0
.look:  nop
        movb @VSTATUS,r0
        jgt .look
        jeq .look
        dec r3
        jne .look
        rt

; how many turns a frame has, in R3; it can run anywhere. A look in the very dot where the frame's flag rises loses the flag, as
; on the real chip, and then the count is of two frames.
count:  movb @VSTATUS,r0
.before: movb @VSTATUS,r0
        jgt .before
        jeq .before
        clr r3
.loop:  inc r3
        movb @VSTATUS,r0
        jgt .loop
        jeq .loop
        rt
count_end:
; a copy of it at R2, and what that finds in hexadecimal
countat: dect r10
        mov r11,*r10
        li r1,count
        mov r2,r4
.copy:  mov *r1+,*r2+
        ci r1,count_end
        jne .copy
        bl *r4
        mov *r10+,r11
        mov r3,r0
        b @hexspace
