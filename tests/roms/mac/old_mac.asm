; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The tests for the first Macintoshes, those with a 68000: 8K, over and over. They find how much memory there is and test
; it, show the other of the two pictures for a moment, count loops between two fields, try the clock's own memory, the
; SCSI, serial and disk controllers, play each kind of sound, and then show the keyboard's codes, by its own cable or by
; the Desktop Bus, and the mouse. The words are in ASCII from $1000 on, 64 to a row.
VIA     equ $E80000             ; its registers are $200 apart
SCSI    equ $580000             ; and these $10
VARS    equ $400
CURSOR  equ VARS
FIELDS  equ VARS+4
SCREEN  equ VARS+8
TOP     equ VARS+12
MOUSEX  equ VARS+16
MOUSEY  equ VARS+18
WHEELS  equ VARS+20             ; the serial chip's two inputs, as they last were
LATEST  equ VARS+24
WORDS   equ $1000
COLUMNS equ 64
STACK   equ $4000

        org $400000
        dwbe 0,STACK,start>>16,start&$FFFF
start:  move.w #$2700,sr
        move.b #$FF,VIA+$600    ; the ROM leaves the address 0; the first picture and sound, loud
        move.b #$6F,VIA+$1E00
        move.b #$F7,VIA+$400    ; quiet, and nobody asks the clock
        move.b #$F7,VIA
        move.b #$7F,VIA+$1C00
        lea 0,a0                ; every 512K gets its number, the highest first
        lea $400000,a1
        moveq #8,d0
.mark:  suba.l #$80000,a1
        subq.w #1,d0
        move.w d0,(a1)
        bne .mark
        moveq #0,d1
.count: cmp.w (a1),d1
        bne .counted
        addq.w #1,d1
        adda.l #$80000,a1
        cmp.w #8,d1
        bne .count
.counted: move.l #$12345678,$100
        lea $20000,a2
        clr.l $100(a2)
        tst.l $100
        bne .sized
        movea.l a2,a1           ; only 128K
.sized: movea.l a1,a3
        moveq #0,d7
        move.l #260,d4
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
        lea 8,a0
.vector: move.l #stuck,(a0)+
        cmpa.l #$100,a0
        bne .vector
        move.l #field,$64
        move.l #wheel,$68
        lea -$5900(a3),a0
        move.l a0,SCREEN
        move.w #5471,d0
.white: clr.l (a0)+
        dbra d0,.white
        movea.l a3,a0
        suba.l #$D900,a0        ; the other picture: greys and stripes, 38 lines each
        moveq #0,d1
.band:  lea patterns,a1
        adda.w d1,a1
        moveq #37,d2
.line:  move.b (a1)+,d0
        lsl.w #8,d0
        move.b (a1),d0
        subq.l #1,a1
        btst #0,d2
        beq .even
        ror.w #8,d0
.even:  moveq #31,d3
.word:  move.w d0,(a0)+
        dbra d3,.word
        dbra d2,.line
        addq.w #2,d1
        cmp.w #18,d1
        bne .band

        move.b #0,VIA+$1800     ; the fields' falling edges
        move.b #$82,VIA+$1C00
        move.w #$2000,sr
        move.b #$2F,VIA+$1E00
        moveq #20,d0
        bsr wait
        move.b #$6F,VIA+$1E00

        lea t_title,a0
        moveq #1,d0
        bsr line
        lea t_ram,a0
        moveq #3,d0
        bsr line
        move.l TOP,d0
        bsr hex8
        bsr space
        bsr verdict
        lea t_loops,a0
        moveq #4,d0
        bsr line
        moveq #1,d0
        bsr wait
        move.w FIELDS,d1
        moveq #0,d0
.loop:  addq.l #1,d0
        cmp.w FIELDS,d1
        beq .loop
        bsr hex4

        moveq #5,d6
        bsr chips

; ---- sound: a tone in each of the two buffers, softer, and the timer's square wave ----
        lea t_sound,a0
        moveq #9,d0
        bsr line
        movea.l TOP,a0
        suba.l #$300,a0
        moveq #37,d2
        bsr tone
        movea.l TOP,a0
        suba.l #$5F00,a0
        moveq #5,d2
        bsr tone
        move.b #$77,VIA         ; on
        moveq #12,d0
        bsr wait
        move.b #$6B,VIA+$1E00
        moveq #12,d0
        bsr wait
        moveq #BUS,d0           ; the SE has only the first one
        bne .square
        move.b #$67,VIA+$1E00
        moveq #12,d0
        bsr wait
.square: move.b #$6F,VIA+$1E00
        movea.l TOP,a0
        suba.l #$300,a0
        move.w #369,d1
.full:  move.w #$FF00,(a0)+
        dbra d1,.full
        move.b #$C0,VIA+$1600
        move.b #$70,VIA+$800
        move.b #$01,VIA+$A00
        moveq #12,d0
        bsr wait
        move.b #0,VIA+$1600
        move.b #$F7,VIA
        lea t_done,a0
        bsr print
        lea t_ready,a0
        moveq #11,d0
        bsr line

; ---- the mouse's wheels interrupt by the 8530 before the SE ----
        lea SCCW,a0
        lea setup,a1
        moveq #7,d1
.set:   move.b (a1),(a0)        ; channel B, and then A
        nop
        move.b (a1)+,2(a0)
        nop
        dbra d1,.set
        move.b SCCR+2,d0        ; how they are now
        lsl.w #8,d0
        move.b SCCR,d0
        and.w #$0808,d0
        move.w d0,WHEELS

; ---- for ever: the last twelve codes and the mouse ----
keys:   moveq #13,d0
        bsr codes
again:  lea t_mouse,a0
        moveq #14,d0
        bsr line
        move.w MOUSEX,d0
        bsr hex4
        bsr space
        move.w MOUSEY,d0
        bsr hex4
        bsr space
        moveq #BUS,d0
        beq .cable
        bsr bus
        bmi again
        bra keys
.cable: move.b VIA,d0
        and.b #8,d0
        bsr hex2
        move.b #0,VIA+$1600     ; what has changed? The line low for a while says that there is a question
        move.b #$C0,VIA+$1800
        move.w #130,d0
.low:   dbra d0,.low
        moveq #$10,d0
        bsr send
        bsr receive
        cmp.b #$7B,d0           ; nothing
        beq again
        bsr note
        bra keys

; 370 words at A0: D2 of them high, and as many low
tone:   move.w #369,d1
        move.w d2,d3
        move.w #$F000,d0
.next:  move.w d0,(a0)+
        subq.w #1,d3
        bne .same
        move.w d2,d3
        eor.w #$E000,d0
.same:  dbra d1,.next
        rts

stuck:  bra stuck
field:  move.b #$02,VIA+$1A00
        addq.w #1,FIELDS
        rte
; A wheel of the mouse has turned; its other contact, which the VIA reads, says which way
wheel:  movem.l d0-d2,-(sp)
        move.b SCCR+2,d0
        lsl.w #8,d0
        move.b SCCR,d0
        and.w #$0808,d0
        move.b VIA,d2
        move.w WHEELS,d1
        eor.w d0,d1
        move.w d0,WHEELS
        btst #11,d1
        beq .down
        moveq #1,d1
        lsr.w #8,d0
        lsl.w #1,d0
        eor.b d2,d0
        btst #4,d0
        bne .right
        moveq #-1,d1
.right: add.w d1,MOUSEX
        bra .end
.down:  btst #3,d1
        beq .end
        moveq #1,d1
        lsl.w #2,d0
        eor.b d2,d0
        btst #5,d0
        bne .up
        moveq #-1,d1
.up:    add.w d1,MOUSEY
.end:   move.b #$10,SCCW
        nop
        move.b #$10,SCCW+2
        movem.l (sp)+,d0-d2
        rte

; the letter D0 at column D1 of row D2
show:   sub.w #' ',d0
        lsl.w #3,d0
        lea font,a0
        adda.w d0,a0
        movea.l SCREEN,a1
        mulu #512,d2
        adda.l d2,a1
        adda.w d1,a1
        moveq #7,d3
.row:   move.b (a0)+,(a1)
        lea 64(a1),a1
        dbra d3,.row
        rts

        include "mac_parts.asm"
        include "../common/ram68000.asm"
        include "../common/text68000.asm"
        align 2
patterns: db $FF,$FF,$AA,$55,$88,$22,$FF,$00,$F0,$F0,$CC,$33,$80,$08,$EE,$BB,$F0,$0F
; the 8530's registers: the inputs' interrupts, and all of them on
setup:  db 15,$08,1,$01,9,$08,$10,$10
t_title: db "VITRINE TESTS THE MACINTOSH",0
t_ram:  db "RAM TO ",0
t_loops: db "LOOPS A FIELD ",0
t_sound: db "SOUND ",0
        align 2
font:   font 8
