; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; Words and numbers on a 68000. The including file has WORDS (an ASCII copy of the screen, COLUMNS to a row), CURSOR (a long
; word: the next letter's place in it), and show, which draws the letter D0 at column D1 of row D2 and may change D0 to D3
; and A0 to A2. Everything here keeps the registers.

; A0's text on row D0
line:   move.l d0,-(sp)
        mulu #COLUMNS,d0
        add.l #WORDS,d0
        move.l d0,CURSOR
        move.l (sp)+,d0
print:  movem.l d0/a0,-(sp)
.next:  moveq #0,d0
        move.b (a0)+,d0
        beq .end
        bsr putc
        bra .next
.end:   movem.l (sp)+,d0/a0
        rts

; GOOD or FAULT from D7, which it clears
verdict: move.l a0,-(sp)
        lea .good,a0
        tst.w d7
        beq .say
        lea .fault,a0
.say:   bsr print
        moveq #0,d7
        movea.l (sp)+,a0
        rts
.good:  db "GOOD",0
.fault: db "FAULT",0
        align 2

hex8:   swap d0
        bsr hex4
        swap d0
hex4:   ror.w #8,d0
        bsr hex2
        ror.w #8,d0
hex2:   ror.b #4,d0
        bsr hex1
        ror.b #4,d0
hex1:   move.l d0,-(sp)
        and.w #15,d0
        cmp.w #10,d0
        bcs .digit
        addq.w #7,d0
.digit: add.w #'0',d0
        bsr putc
        move.l (sp)+,d0
        rts

space:  move.l d0,-(sp)
        moveq #' ',d0
        bsr putc
        move.l (sp)+,d0
        rts
putc:   movem.l d0-d3/a0-a2,-(sp)
        movea.l CURSOR,a0
        move.b d0,(a0)+
        move.l a0,CURSOR
        move.l a0,d2
        sub.l #WORDS+1,d2
        divu #COLUMNS,d2
        move.l d2,d1
        swap d1
        and.w #$FF,d0
        bsr show
        movem.l (sp)+,d0-d3/a0-a2
        rts
