; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The tests for the Macintoshes that came after the II's family. They find the memory and test it, test the picture's, show
; each depth of colour, count loops between two ticks, try the controllers and the board's own parts, and play the sound
; chip. The file that includes this has the addresses, and four routines: board (it leaves the memory's end in A3 and goes on
; at A6, without a stack), picture (SCREEN, ROW and D6 lines), ticks and own. The words are in ASCII from BASE+$1000 on.
VARS    equ BASE+$400
CURSOR  equ VARS
FIELDS  equ VARS+4
SCREEN  equ VARS+8
TOP     equ VARS+12
MOUSEX  equ VARS+16
MOUSEY  equ VARS+18
LATEST  equ VARS+24
ROW     equ VARS+50
WORDS   equ BASE+$1000
COLUMNS equ 64
STACK   equ BASE+$4000

        org ROM
        dwbe STACK>>16,STACK&$FFFF,start>>16,start&$FFFF
start:  move.w #$2700,sr
        lea .sized,a6
        bra board
.sized: lea 0,a0
        movea.l a3,a1
        moveq #0,d7
        move.l #1028,d4
        lea .tested,a6
        bra ramtest
.tested: lea STACK,sp
        lea VARS,a0
.clear: clr.l (a0)+
        cmpa.l #WORDS,a0
        bne .clear
.space: move.l #$20202020,(a0)+
        cmpa.l #WORDS+42*COLUMNS,a0
        bne .space
        move.l a3,TOP
        lea BASE+8,a0
.vector: move.l #stuck,(a0)+
        cmpa.l #BASE+$100,a0
        bne .vector
        move.l #tick,BASE+$64
        move.l #queue,BASE+$68  ; (the sound chip asks in the Portable)
        move.l #BASE,d0
        beq .base
        dwbe $4E7B,$0801        ; movec d0,vbr
.base:  move.w d7,-(sp)
        moveq #0,d7
        bsr picture
        movea.l SCREEN,a0
        move.w ROW,d0
        mulu d6,d0
        lsr.l #2,d0
        subq.l #1,d0
.wipe:  clr.l (a0)+
        subq.l #1,d0
        bpl .wipe
        move.w d7,d5
        move.w (sp)+,d7
        bsr ticks
        move.b #0,VIA+$1800
        move.b #$82,VIA+$1C00
        move.w #$2000,sr

        lea t_title,a0
        moveq #1,d6
        bsr row
        addq.w #1,d6
        lea t_ram,a0
        bsr row
        move.l TOP,d0
        bsr hex8
        bsr space
        bsr verdict
        lea t_picture,a0
        bsr row
        move.w d5,d7
        bsr verdict
        lea t_loops,a0
        bsr row
        bsr count
        moveq #CACHES,d1
        beq .boards
        lea t_caches,a0
        bsr print
        moveq #CACHES,d1
        move.l #$80008000,d0
        cmp.w #2,d1
        beq .on
        move.l #$0808,d0        ; both cleared, and on
        dwbe $4E7B,$0002        ; movec d0,cacr
        move.l #$0101,d0
.on:    dwbe $4E7B,$0002
        bsr count
        moveq #0,d0
        dwbe $4E7B,$0002
.boards: bsr own
        bsr serial
        bsr sounds
        moveq #KEYS,d0
        bne rest
        addq.w #1,d6
        lea t_ready,a0
        bsr row
stuck:  bra stuck

queue:  tst.b SOUND+$804
        rte

; How many megabytes are there from 0 on, up to the ROM? To A5 with the end in A3
count_ram: lea ROM,a1
.mark:  suba.l #$100000,a1
        move.l a1,(a1)
        cmpa.l #0,a1
        bne .mark
        movea.l a1,a3
.next:  cmpa.l (a3),a3
        bne .end
        adda.l #$100000,a3
        cmpa.l #ROM,a3
        bne .next
.end:   jmp (a5)

        include "mac_colour.asm"
        include "mac_parts.asm"
        include "../common/ram68000.asm"
        include "../common/text68000.asm"
t_ram:  db "RAM TO ",0
t_picture: db "PICTURE ",0
t_loops: db "LOOPS A TICK ",0
t_caches: db "  WITH CACHES ",0
        align 2
font:   font 8
