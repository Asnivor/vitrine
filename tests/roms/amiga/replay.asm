; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; Our own ROM for the Action Replay's place, 1K over and over. Its button's interrupt looks at what the cartridge has,
; writes the result in the last row of the text in memory, makes the screen's border green and leaves by way of a
; breakpoint, whose interrupt writes a word more.
        cpu 68000
CART    equ $400000
RAM     equ $440000
FROM    equ 62                  ; and on the stack
BACK    equ RAM+$200            ; where the program was
MARK    equ RAM+$204
NOTED   equ $44F000             ; what went to the custom chips
HW      equ $DFF000
LOOP    equ $380
WORDS   equ $1780               ; row 24

        org CART
        ds $7C,0
        dwbe stopped>>16,stopped&$FFFF  ; level 7
stopped: movem.l d0-d7/a0-a6,-(sp) ; the program's stack, which writing reaches
        move.w CART+2,d7        ; why
        and.w #3,d7
        moveq #0,d6             ; the faults
        move.l $7C,d0           ; the ROM lies over the chip memory
        cmp.l #stopped,d0
        beq .over
        addq.w #1,d6
.over:  move.w #0,CART+6        ; no longer
        move.l $7C,d0
        cmp.l #stopped,d0
        bne .gone
        addq.w #1,d6
.gone:  cmp.w #3,d7
        beq reset
        cmp.w #1,d7
        beq broken

        lea t_memory,a0         ; the button
        cmp.l #$5AA5C33C,MARK
        beq .kept
        addq.w #1,d6
.kept:  move.w #$0A0,HW+$180
        cmp.w #$0A0,NOTED+$180
        beq .noted
        addq.w #1,d6
.noted: lea WORDS,a1
        bsr say
        move.l FROM(sp),BACK
        move.l #LOOP,FROM(sp)
        lea code,a0
        lea LOOP,a1
        move.l (a0)+,(a1)+
        move.l (a0)+,(a1)+
        bra leave
broken: lea t_broken,a0
        lea WORDS+20,a1
        bsr say
        move.l BACK,FROM(sp)
        bra leave
reset:  move.l #$5AA5C33C,MARK
leave:  move.w #3,CART          ; breakpoints on, and done
        movem.l (sp)+,d0-d7/a0-a6
        rte
say:    tst.w d6
        beq .next
        lea t_fault,a0
.next:  move.b (a0)+,d0
        beq .end
        move.b d0,(a1)+
        bra .next
.end:   rts
code:   tst.b $BFE001           ; a breakpoint: this, over and over
        bra code
        nop
t_memory: db "FREEZER GOOD",0
t_broken: db "BREAKPOINT GOOD",0
t_fault: db "FREEZER FAULT",0
        ds $400-($-CART),0
