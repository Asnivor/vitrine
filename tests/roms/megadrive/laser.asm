; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own boot ROM for testing the LaserActive's player, 8K. The second processor asks the player's registers:
; that inputs wait until they are let through, that the disc of disc.asm is found and starts, what is on it, a seek, a
; point to stop at, and an error. The page ends in the console's RAM as well, as bytes.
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

sub:    lea IN,a0
        lea OUT,a1
        lea SANSWER+2,a2
        clr.w SANSWER
; an input waits, and is let through
        move.b #$00,(a0)
        move.b #$12,14(a0)
        move.b 22(a1),d0        ; not yet
        lsl.w #8,d0
        move.b #$80,(a0)
        move.b 22(a1),d0
        bsr give
; the disc is in: its kind, and what is known of it
        move.b 4(a1),d0
        lsl.w #8,d0
        move.b 16(a1),d0
        bsr give
; it starts, and is ready
        move.b #$05,4(a0)
        move.b 12(a1),d0        ; busy, with the tray closed
        lsl.w #8,d0
.spin:  move.b 12(a1),d0
        bmi .spin
        bsr give
; its first and last track, and the kind of the first
        move.b #$A0,10(a0)
        move.b 38(a1),d0
        lsl.w #8,d0
        move.b #$01,10(a0)
        move.b 34(a1),d0
        bsr give
; to 2 seconds and 5 blocks
        move.b #$02,12(a0)
        move.b #$00,18(a0)
        move.b #$02,20(a0)
        move.b #$05,22(a0)
        move.b #$25,4(a0)
        move.b 12(a1),d0        ; it seeks
        lsl.w #8,d0
.seek:  move.b 12(a1),d0
        bmi .seek
        bsr give
; and it stops at 2 seconds and 20 blocks
        move.b #$03,12(a0)
        move.b #$20,22(a0)
.play:  move.b 18(a1),d0        ; the errors say so
        beq .play
        lsl.w #8,d0
        move.b #$00,10(a0)
        move.b 40(a1),d0        ; the block
        bsr give
; a request that there isn't
        move.b #$28,4(a0)
        move.b 14(a1),d0
        lsl.w #8,d0
        move.b 18(a1),d0
        bsr give
.stop:  bra .stop

give:   move.w d0,(a2)+
        addq.w #1,SANSWER
        rts

names:  dwbe t_hold,t_disc,t_spin,t_tracks,t_seek,t_stop,t_error
t_title: db 10,"VITRINE LASERACTIVE TEST",10,0
t_hold: db 10,"HELD BACK      ",0
t_disc: db 10,"THE DISC       ",0
t_spin: db 10,"IT STARTS      ",0
t_tracks: db 10,"TRACKS, KIND   ",0
t_seek: db 10,"A SEEK         ",0
t_stop: db 10,"IT STOPS AT    ",0
t_error: db 10,"NO SUCH THING  ",0
t_done: db 10,10,"ALL SEEN",0
t_never: db 10,10,"NO ANSWER",0
t_good: db "GOOD",0
t_bad:  db "BAD",0
        align 2

text_mode:
        dwbe $8004,$8174,$8230,$8300,$8407,$8554,$8700,$8AFF,$8B00,$8C81,$8D2B,$8F02,$9001,$9100,$9200,0
colours:
        dwbe $000,$EEE,$00E,$0E0,$E00,$0EE,$EE0,$E0E,$888,$444,$26A,$A62,$6A2,$2A6,$A26,$62A
font:   font 8
