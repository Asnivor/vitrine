; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; What laser.asm and laserdisc.asm share: the console's program, which starts the second processor and shows its seven
; answers. They go on with `sub`, the second processor's program, `names`, and laser_end.asm.
        cpu 68000
DATA    equ $C00000
CTRL    equ $C00004
TONES   equ $C00011
VARS    equ $FF8000
TICKS   equ VARS
PLACE   equ VARS+4
LOG     equ $FF9000
STACK   equ $FFFF00
PLANE   equ $C000
WINDOW  equ $020000             ; the program RAM
GA      equ $A12000             ; the gate array from the console's side
ANSWER  equ $A12020
SANSWER equ $FF8020             ; and from the other one's
IN      equ $FDFE41             ; the player's registers, by odd bytes
OUT     equ $FDFE81

        org 0
        dwbe STACK>>16,STACK&$FFFF
        dwbe 0,start
        dwbe 0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault
        dwbe 0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault
        dwbe 0,fault,0,fault,0,none,0,none,0,none,0,none,0,none,0,none,0,blank,0,none
        dwbe 0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault
        dwbe 0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault
        dwbe 0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault
        dwbe 0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault
        org $100
        db "SEGA MEGA DRIVE VITRINE'S TEST ROM FOR THE LASER"

start:  move.w #$2700,sr
        move.b $A10001,d0
        and.b #$0F,d0
        beq .open
        move.l #$53454741,$A14000
.open:  lea STACK,sp
        lea VARS,a0
        move.w #$7FF,d0
.clear: clr.l (a0)+
        dbra d0,.clear
        move.b #$9F,TONES
        move.b #$BF,TONES
        move.b #$DF,TONES
        move.b #$FF,TONES
        lea text_mode,a0
        bsr registers
        bsr clear_vram
        lea colours,a0
        move.l #$C0000000,CTRL
        moveq #15,d0
.pal:   move.w (a0)+,DATA
        dbra d0,.pal
        move.l #$40000010,CTRL
        move.l #0,DATA
        bsr load_font
        move.w #$2000,sr
        lea t_title,a0
        bsr print

; this ROM goes to the program RAM's start, with the other processor's vectors
        move.w #$0002,GA        ; the bus
.bus:   btst #1,GA+1
        beq .bus
        move.b #0,GA+3
        lea 0,a0
        lea WINDOW,a1
        move.w #$7FF,d0
.copy:  move.l (a0)+,(a1)+
        dbra d0,.copy
        lea vectors,a0
        lea WINDOW,a1
        moveq #31,d0
.vcopy: move.l (a0)+,(a1)+
        dbra d0,.vcopy
        move.b #1,GA+1          ; and it runs

; seven answers, each with its line
        lea names,a2
        lea ANSWER+2,a3
        moveq #6,d3
.line:  movea.w (a2)+,a0
        bsr print
        move.l #$600000,d1
.wait:  subq.l #1,d1
        beq .never
        move.w ANSWER,d0        ; how many there are
        add.w d3,d0
        cmp.w #7,d0
        blt .wait
        move.w (a3)+,d0
        bsr hex4
        dbra d3,.line
        lea t_done,a0
        bsr print
        bra .page
.never: lea t_never,a0
        bsr print

.page:  move.w #$2700,sr
        move.l #$00000003,CTRL
        lea LOG,a0
        move.w #64*28-1,d0
.log:   move.w DATA,d1
        move.b d1,(a0)+
        dbra d0,.log
        move.w #$2000,sr
.on:    bra .on

blank:  addq.w #1,TICKS
        move.l d0,-(sp)
        move.w CTRL,d0
        move.l (sp)+,d0
        rte
none:   rte
fault:  move.w #$2700,sr
        move.w #$8700,CTRL
        move.l #$C0000000,CTRL
        move.w #$00E,DATA
.stop:  bra .stop

        include "text.asm"

; ==== the second processor's program ====
vectors:
        dwbe 0,$5F00,0,sub
        dwbe 0,crash,0,crash,0,crash,0,crash,0,crash,0,crash,0,crash,0,crash,0,crash,0,crash
        dwbe 0,crash,0,crash,0,crash,0,crash,0,crash,0,crash,0,crash,0,crash,0,crash,0,crash
        dwbe 0,crash,0,crash,0,crash,0,crash,0,crash,0,crash,0,crash,0,crash,0,crash,0,crash

crash:  bra crash

