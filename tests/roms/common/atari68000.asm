; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; What the ST, the TT and the Falcon have in common: their addresses, and the tests of the 68901, the YM2149, the blitter,
; the STE's sound, the WD1772 and the keyboard's processor. Each test writes its words on the row D0.
; The including file has VARS, WORDS, COLUMNS, CURSOR and show (text68000.asm), SCREEN and MONO (not 0 if the monitor is).

VIDEO   equ $FFFF8200           ; the base at 1 and 3
SYNC    equ $FFFF820A
PALETTE equ $FFFF8240
MODE    equ $FFFF8260
DMA     equ $FFFF8604           ; the data, and 2 on what it is
PSG     equ $FFFF8800
SAMPLES equ $FFFF8900
BLITTER equ $FFFF8A00
MEGA    equ $FFFF8E00           ; the Mega STE's and the TT's control of interrupts
MFP     equ $FFFFFA00
ACIA    equ $FFFFFC00

FRAMES  equ VARS                ; words
TICKS   equ VARS+2              ; timer C's
LINES   equ VARS+4              ; timer B's
SAVED   equ VARS+8              ; for a bus error: the stack, and where to go on
RESUME  equ VARS+12
CURSOR  equ VARS+16
MONO    equ VARS+20
LEVEL   equ VARS+22             ; the processor's status outside interrupts
AT      equ VARS+24
LATEST  equ VARS+32             ; the last bytes from the keyboard

; Interrupts of the frame and of the 68901's timers: C 200 a second, B one every tenth line. Changes D0 and A0.
start_interrupts:
        lea 8,a0
.vector: move.l #unexpected,(a0)+
        cmpa.l #$400,a0
        bne .vector
        move.l #bus_error,8
        move.l #ignored,$68
        move.l #frame,$70
        move.l #tick,$114
        move.l #tenth,$120
        clr.l FRAMES
        clr.l LINES
        move.w #$2700,LEVEL
        lea MEGA+1,a0
        bsr probe
        tst.w d0
        bne .plain
        move.b #$14,MEGA+1      ; levels 2 and 4, and the 68901
        move.b #$40,MEGA+$0D
.plain: move.b #$40,MFP+$17     ; the vectors, let go by themselves
        move.b #0,MFP+$1B
        move.b #$50,MFP+$1D     ; C: 2.4576 MHz by 64 by 192
        move.b #192,MFP+$23
        move.b #10,MFP+$21
        move.b #8,MFP+$1B
        move.b #1,MFP+7
        move.b #$20,MFP+9
        move.b #1,MFP+$13
        move.b #$20,MFP+$15
        move.w #$2300,LEVEL
        move.w #$2300,sr
        rts
frame:  addq.w #1,FRAMES
ignored: rte
tick:   addq.w #1,TICKS
        rte
tenth:  addq.w #1,LINES
        rte
; Without the RAM's words there is nothing better to do than stop.
unexpected: bra unexpected

; Is there something at A0? D0 is 0 if so.
probe:  move.l #.none,RESUME
        move.l sp,SAVED
        tst.b (a0)
        moveq #0,d0
        rts
.none:  moveq #1,d0
        rts
bus_error:
        movea.l SAVED,sp
        move.w LEVEL,sr
        move.l a0,-(sp)
        movea.l RESUME,a0
        move.l a0,AT
        movea.l (sp)+,a0
        move.l AT,-(sp)
        rts

wait:   move.w FRAMES,d1        ; D0 frames
.same:  cmp.w FRAMES,d1
        beq .same
        subq.w #1,d0
        bne wait
        rts

timing: lea .loops,a0
        bsr line
        moveq #1,d0
        bsr wait
        move.w FRAMES,d1
        moveq #0,d0
.count: addq.l #1,d0
        cmp.w FRAMES,d1
        beq .count
        bsr hex4
        lea .ticks,a0
        bsr print
        clr.l LINES
        move.w TICKS,d3
        moveq #10,d0
        bsr wait
        move.w TICKS,d0
        sub.w d3,d0
        move.w LINES,d3
        bsr hex2
        lea .lines,a0
        bsr print
        move.w d3,d0
        bra hex2
.loops: db "LOOPS A FRAME ",0
.ticks: db "  IN TEN FRAMES TIMER C ",0
.lines: db " TIMER B ",0
        align 2

; Copies the ROM's first bytes with the blitter, then each word crossed with the next.
blitter: lea .title,a0
        bsr line
        lea BLITTER,a0
        bsr probe
        tst.w d0
        bne none
        lea BLITTER,a0
        move.w #2,$20(a0)
        move.w #2,$22(a0)
        move.l #rom,$24(a0)
        move.w #$FFFF,$28(a0)
        move.w #$FFFF,$2A(a0)
        move.w #$FFFF,$2C(a0)
        move.w #2,$2E(a0)
        move.w #2,$30(a0)
        move.l #BUFFER,$32(a0)
        move.w #16,$36(a0)
        move.w #8,$38(a0)
        move.w #$0203,$3A(a0)
        move.b #0,$3D(a0)
        move.b #$C0,$3C(a0)
.busy:  btst #7,$3C(a0)
        bne .busy
        lea rom,a1
        lea BUFFER,a2
        moveq #127,d1
.check: move.w (a1)+,d0
        cmp.w (a2)+,d0
        beq .right
        addq.w #1,d7
.right: dbra d1,.check
        move.l #rom+2,$24(a0)
        move.l #BUFFER,$32(a0)
        move.w #8,$38(a0)
        move.b #$06,$3B(a0)
        move.b #$C0,$3C(a0)
.busy2: btst #7,$3C(a0)
        bne .busy2
        lea rom,a1
        lea BUFFER,a2
        moveq #127,d1
.check2: move.w (a1)+,d0
        move.w (a1),d2
        eor.w d2,d0
        cmp.w (a2)+,d0
        beq .right2
        addq.w #1,d7
.right2: dbra d1,.check2
        bra verdict
.title: db "BLITTER ",0
        align 2
none:   lea .none,a0
        bra print
.none:  db "NONE",0
        align 2

; The disk controller's registers by way of the DMA chip, and then track 0 of a drive without a disk
disk:   lea .title,a0
        bsr line
        move.b #14,PSG
        move.b #$25,PSG+2       ; the first drive, the first side
        move.w #$82,DMA+2
        move.w #$5A,DMA
        move.w #$84,DMA+2
        move.w #$C3,DMA
        bsr .pause
        move.w #$82,DMA+2
        bsr .pause
        move.w DMA,d0
        cmp.b #$5A,d0
        beq .track
        addq.w #1,d7
.track: move.w #$84,DMA+2
        bsr .pause
        move.w DMA,d0
        cmp.b #$C3,d0
        beq .sector
        addq.w #1,d7
.sector: bsr verdict
        move.w #$80,DMA+2
        move.w #$03,DMA
        move.w FRAMES,d2
.busy:  btst #5,MFP+1
        beq .there
        move.w FRAMES,d0
        sub.w d2,d0
        cmp.w #200,d0
        bcs .busy
.there: bsr space
        move.w DMA,d0
        bsr hex2
        move.b #14,PSG
        move.b #$27,PSG+2
        rts
.pause: moveq #100,d0
.more:  dbra d0,.more
        rts
.title: db "DISK CONTROLLER ",0
        align 2

; The keyboard's processor is reset and answers with its version.
keyboard: lea .title,a0
        bsr line
        move.b #3,ACIA
        move.b #$16,ACIA
        move.b #3,ACIA+4
        move.b #$15,ACIA+4
        move.b #$90,ACIA+6      ; (and something for MIDI)
        move.b #$80,d0
        bsr send
        moveq #1,d0
        bsr send
        move.w FRAMES,d2
.wait:  btst #0,ACIA
        bne .there
        move.w FRAMES,d0
        sub.w d2,d0
        cmp.w #100,d0
        bcs .wait
.there: move.b ACIA+2,d0
        bra hex2
.title: db "KEYBOARD ANSWERS ",0
        align 2
send:   btst #1,ACIA
        beq send
        move.b d0,ACIA+2
        rts

; Each of the YM2149's three notes, and its noise dying away
notes:  lea .title,a0
        bsr line
        lea .registers,a1
.next:  move.b (a1)+,d1
        bmi .end
        cmp.b #$40,d1
        beq .wait
        move.b d1,PSG
        move.b (a1)+,PSG+2
        bra .next
.wait:  moveq #12,d0
        bsr wait
        bra .next
.end:   lea t_done,a0
        bra print
.registers:
        db 0,$1C,1,1, 2,$EE,3,0, 4,$A9,5,0, 6,12, 11,0,12,16
        db 7,$FE,8,12,$40, 7,$FD,8,0,9,12,$40, 7,$FB,9,0,10,12,$40
        db 7,$F7,10,0,8,16,13,0,$40,$40, 7,$FF,8,0,$FF
.title: db "SOUND ",0
t_done: db "DONE",0
        align 2

; The STE's samples: a wave of 64 bytes, over and over, at two rates
samples: lea .title,a0
        bsr line
        lea SAMPLES+1,a0
        bsr probe
        tst.w d0
        bne none
        lea BUFFER,a1
        moveq #-64,d1
.wave:  move.b d1,(a1)+
        addq.b #4,d1
        cmp.b #64,d1
        bne .wave
.fall:  move.b d1,(a1)+
        subq.b #4,d1
        cmp.b #-64,d1
        bne .fall
        move.b #0,SAMPLES+3
        move.b #hi(BUFFER),SAMPLES+5
        move.b #lo(BUFFER),SAMPLES+7
        move.b #0,SAMPLES+$0F
        move.b #hi(BUFFER+64),SAMPLES+$11
        move.b #lo(BUFFER+64),SAMPLES+$13
        move.b #$81,SAMPLES+$21
        move.b #3,SAMPLES+1
        moveq #12,d0
        bsr wait
        move.b #$82,SAMPLES+$21
        moveq #12,d0
        bsr wait
        move.b #0,SAMPLES+1
        lea t_done,a0
        bra print
.title: db "SAMPLES ",0
        align 2

; For ever: the last sixteen bytes from the keyboard, its mouse and its joysticks
keys:   lea .title,a0
        moveq #13,d0
        bsr line
        lea LATEST,a0
        moveq #15,d1
.show:  move.b (a0)+,d0
        bsr hex2
        bsr space
        dbra d1,.show
        lea t_more,a0
        moveq #14,d0
        bsr line
        bsr more_keys
.wait:  btst #0,ACIA
        beq .again
        lea LATEST,a0
        moveq #14,d1
.move:  move.b 1(a0),(a0)+
        dbra d1,.move
        move.b ACIA+2,(a0)
        btst #0,ACIA
        bne .wait
.again: bra keys
.title: db "KEYS ",0
t_more: db "PADS ",0
        align 2
