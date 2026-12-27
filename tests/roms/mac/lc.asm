; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our own ROM for the Macintosh LC and LC II: 8K, over and over. later_mac.asm has what it does; egret.asm lets it go.
        cpu 68000
ROM     equ $A00000
BASE    equ $80000
VIA     equ $F00000
SCCR    equ $F04000
SCCW    equ SCCR
SCSI    equ $F10000
SOUND   equ $F14000
IWM     equ $F16000
ARIEL   equ $F24000
RBV     equ $F26000
VIDEO   equ $F40000
CACHES  equ 1
KEYS    equ 0                   ; they'd need the Egret's own program
        include "later_mac.asm"

; Where is there memory? With room for 8 MB of SIMMs first, and then the board's own after them
board:  move.b #0,VIA+$1E00
        move.b #$20,VIA+$600
        move.b #$30,VIA
        move.b #$30,VIA+$400
        move.b #$C0,RBV+1
        lea .simms,a5
        bra count_ram
.simms: moveq #0,d1
        move.l a3,d0
        beq .set
        move.b #$40,d1
        cmp.l #$200000,d0
        beq .set
        move.b #$80,d1
        cmp.l #$400000,d0
        beq .set
        move.b #$C0,d1
.set:   move.b d1,RBV+1
        movea.l a6,a5
        bra count_ram

; The picture's 512K, 1024 bytes to a line, and each depth of colour
picture: lea VIDEO,a0
        lea VIDEO+$80000,a1
        lea .tested,a6
        bra ramtest
.tested: move.b RBV+$10,d6       ; which monitor?
        and.w #$38,d6
        moveq #0,d5
.depth: move.b d5,RBV+$10
        move.b #0,ARIEL
        moveq #0,d3
.colour: move.w d3,d0           ; the dot's bits are the highest
        moveq #8,d1
        moveq #1,d2
        lsl.w d5,d2
        sub.w d2,d1
        bmi .most
        lsr.w d1,d0
.most:  bsr colour
        moveq #2,d0
.part:  swap d1
        move.b d1,ARIEL+1
        swap d1
        lsl.l #8,d1
        dbra d0,.part
        addq.w #1,d3
        cmp.w #256,d3
        bne .colour
        lea VIDEO,a0
        move.w #1024,d0
        move.w d6,-(sp)
        move.w #480,d6
        bsr bars
        move.w (sp)+,d6
        moveq #20,d0
        bsr pause
        addq.w #1,d5
        cmp.w #4,d5
        bcs .depth
        bne .text
        cmp.w #$10,d6           ; sixteen bits only fit on the 12-inch one
        beq .depth
.text:  move.b #0,RBV+$10
        move.b #$7F,ARIEL
        moveq #2,d0
.white: move.b #$FF,ARIEL+1
        dbra d0,.white
        move.b #$FF,ARIEL
        moveq #2,d0
.black: move.b #0,ARIEL+1
        dbra d0,.black
        move.l #VIDEO,SCREEN
        move.w #1024,ROW
        move.w #480,d6
        rts

ticks:  rts                     ; the V8 makes them
own:    bra scsi
t_title: db "VITRINE TESTS THE MACINTOSH LC",0
        align 2
