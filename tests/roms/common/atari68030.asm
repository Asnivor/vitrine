; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; What the TT and the Falcon have beside the ST's parts (atari68000.asm): a 68030, perhaps a 68882, a clock with its fifty
; bytes, a Z8530, and pictures of four planes. STRIDE is a line's bytes, TWICE isn't 0 if a letter's lines are drawn twice.

CLOCK   equ $FFFF8961           ; the register's number, and 2 on its data
SERIAL  equ $FFFF8C81

; The caches: the loops of one frame without them and with both
caches: lea .title,a0
        bsr line
        moveq #0,d0
        dwbe $4E7B,$0002        ; movec d0,cacr
        bsr count
        move.l #$0808,d0        ; both cleared
        dwbe $4E7B,$0002
        move.l #$0101,d0
        dwbe $4E7B,$0002
        bsr count
        bra coprocessor
.title: db "WITHOUT CACHES",0
        align 2

count:  bsr space
        moveq #1,d0
        bsr wait
        move.w FRAMES,d1
        moveq #0,d0
.count: addq.l #1,d0
        cmp.w FRAMES,d1
        beq .count
        bra hex4

; The root of a number's square is the number.
coprocessor:
        lea .title,a0
        bsr print
        move.l $2C,-(sp)
        move.l #bus_error,$2C   ; no such instruction without it
        move.l #.none,RESUME
        move.l sp,SAVED
        move.l #1234567,d0
        dwbe $F200,$4000        ; fmove.l d0,fp0
        dwbe $F200,$0023        ; fmul.x fp0,fp0
        dwbe $F200,$0004        ; fsqrt.x fp0
        dwbe $F201,$6000        ; fmove.l fp0,d1
        move.l (sp)+,$2C
        cmp.l d0,d1
        beq .right
        addq.w #1,d7
.right: bra verdict
.none:  move.l (sp)+,$2C
        bra none
.title: db "  68882 ",0
        align 2

; The clock's time and date, and its bytes' sum, which it keeps with them
clock:  lea .title,a0
        bsr line
        lea .registers,a1
.next:  moveq #0,d2
        move.b (a1)+,d2
        bmi .sum
        move.b d2,CLOCK
        move.b CLOCK+2,d0
        bsr hex2
        bra .next
.sum:   moveq #0,d1
        moveq #14,d2
.byte:  move.b d2,CLOCK
        move.b CLOCK+2,d0
        add.b d0,d1
        addq.w #1,d2
        cmp.w #62,d2
        bne .byte
        move.b #63,CLOCK
        cmp.b CLOCK+2,d1
        beq .right
        addq.w #1,d7
.right: bsr space
        bsr verdict
        lea .serial,a0
        bsr print
        move.b #0,SERIAL
        move.b SERIAL,d0
        bsr hex2
        move.b SERIAL+4,d0
        bra hex2
.registers: db 9,8,7,4,2,0,$FF
.title: db "CLOCK ",0
.serial: db "  8530 ",0
        align 2

; Sixteen bars from the line A0, each word of a plane the same, to A1
bars16: moveq #0,d1
.bar:   move.w d1,d0
        moveq #3,d2
.plane: clr.w (a0)
        lsr.w #1,d0
        bcc .zero
        move.w #$FFFF,(a0)
.zero:  addq.l #2,a0
        dbra d2,.plane
        addq.w #1,d1
        cmp.w #20,d1
        bne .same
        moveq #0,d1
.same:  cmpa.l a1,a0
        bcs .bar
        rts
; 256 colours: eight planes, in bars of sixteen dots that move on every STRIDE*8 bytes
bars256: moveq #0,d3
.row:   move.w d3,d1
        move.w STRIDE,d4
        lsl.w #3,d4
.bar:   move.w d1,d0
        moveq #7,d2
.plane: clr.w (a0)
        lsr.w #1,d0
        bcc .zero
        move.w #$FFFF,(a0)
.zero:  addq.l #2,a0
        dbra d2,.plane
        addq.w #1,d1
        sub.w #16,d4
        bne .bar
        add.w #20,d3
        cmpa.l a1,a0
        bcs .row
        rts
clear:  clr.l (a0)+
        cmpa.l a1,a0
        bcs clear
        rts

; the letter D0 at column D1 of row D2, in one plane or in four
show:   sub.w #' ',d0
        lsl.w #3,d0
        lea font,a0
        adda.w d0,a0
        lea SCREEN,a1
        mulu STRIDE,d2
        lsl.l #3,d2
        tst.b TWICE
        beq .once
        add.l d2,d2
.once:  adda.l d2,a1
        tst.b MONO
        bne .place
        move.w d1,d0
        and.w #1,d0
        lsr.w #1,d1
        lsl.w #3,d1
        add.w d0,d1
.place: adda.w d1,a1
        movea.w STRIDE,a2
        moveq #7,d3
.row:   move.b (a0)+,d0
        bsr .line
        tst.b TWICE
        beq .next
        bsr .line
.next:  dbra d3,.row
        rts
.line:  move.b d0,(a1)
        tst.b MONO
        bne .down
        move.b d0,2(a1)
        move.b d0,4(a1)
        move.b d0,6(a1)
.down:  adda.l a2,a1
        rts
font:   font 8
