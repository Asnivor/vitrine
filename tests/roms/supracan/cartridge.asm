; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test cartridge for the Super A'Can. It says:
;   RAM, VRAM    what it wrote is there again
;   LOCKOUT      the UM6650's first letter
;   SAVES        the battery's memory
;   FILL, PICTURE DMA, DMA   the transfers: noughts, the picture's data, and four small ones of the other kind
;   TIMER, LINES, RASTER     how many interrupts there are in ten pictures
;   SOUND        the other processor's answer, its timer in sixty pictures, a call, and a stream's end
;   PADS         both controllers, until each contact has been seen
; To the right are sprites in several sizes, one that mixes and one that masks, a square that is turned, and a round window
; that adds; below a band whose lines move, over one whose lines are turned upside down. With L held at the sound's test the
; picture has 256 dots and 224 lines.
        cpu 68000
SOUND   equ $E80000
SYSTEM  equ $E90000
SAVES   equ $EC0001
VIDEO   equ $F00000
COLORS  equ $F00200
VRAM    equ $F40000
TEXT    equ $F52000
OBJECT  equ $F55000             ; the first sprite
VARS    equ $FF8000
TICKS   equ VARS                ; pictures
TIMERS  equ VARS+2
LINES   equ VARS+4
RASTERS equ VARS+6
ANSWERS equ VARS+8
COLUMN  equ VARS+10
ROW     equ VARS+12
SEEN    equ VARS+16             ; the contacts that were on
LOGAT   equ VARS+20
COPY    equ VARS+$40
LOG     equ VARS+$100
STACK   equ $FFFF00

        org 0
        dwbe STACK>>16,STACK&$FFFF
        dwbe 0,start
        dwbe 0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault
        dwbe 0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault
        dwbe 0,fault,0,fault,0,fault,0,fault,0,fault
        dwbe 0,timer,0,line,0,raster,0,answer,0,blank

        org $100
start:  move.w #$2700,sr
        lea $FF0000,a0          ; all of the RAM, with a number of its own in each word
        move.w #$7FFF,d0
.fill:  move.w d0,(a0)+
        dbra d0,.fill
        moveq #0,d6
        lea $FC0000,a0          ; which is there four times
        move.w #$7FFF,d0
.check: cmp.w (a0)+,d0
        beq .same
        moveq #1,d6
.same:  dbra d0,.check
        moveq #0,d5
        lea VRAM,a0
        moveq #1,d1
.vbank: move.w #$7FFF,d0
.vfill: move.w d0,(a0)+
        dbra d0,.vfill
        dbra d1,.vbank
        lea VRAM,a0
        moveq #1,d1
.vnext: move.w #$7FFF,d0
.vcheck: cmp.w (a0)+,d0
        beq .vsame
        moveq #1,d5
.vsame: dbra d0,.vcheck
        dbra d1,.vnext
        lea VARS,a0
        move.w #$FFF,d0
.vars:  clr.w (a0)+
        dbra d0,.vars
        lea STACK,sp
        move.l #LOG,LOGAT
        move.w #1,ROW
        move.w #1,COLUMN

; the picture's memory: first all noughts
        lea fills,a0
        bsr transfer
        moveq #0,d4
        lea VRAM,a0
        move.w #$7FFF,d0
.empty: tst.l (a0)+
        beq .nought
        moveq #1,d4
.nought: dbra d0,.empty
        moveq #0,d3             ; then font, tiles, and maps
        lea parts,a4
        moveq #2,d7
.part:  move.l a4,a0
        bsr transfer
        move.w (a4),d0          ; is it there?
        move.l 8(a4),a1
        move.l 2(a4),a2
        cmp.w #$F4,2(a4)
        beq .whole
        add.l #VRAM,a2
.whole: move.w (a1)+,d1
        cmp.w (a2)+,d1
        beq .equal
        moveq #1,d3
.equal: dbra d0,.whole
        add.w #16,a4
        dbra d7,.part

        lea COLORS,a0
        moveq #0,d0
.color: move.w d0,d1
        mulu #$04D3,d1
        and.w #$7FFF,d1
        move.w d1,(a0)+
        addq.w #1,d0
        cmp.w #256,d0
        bne .color
        move.w #$2400,COLORS
        move.w #$7FFF,COLORS+6
        move.w #$3084,COLORS+$42
        move.w #$2C63,COLORS+$44
        lea registers,a0
.set:   move.w (a0)+,d0
        bmi .shown
        lea VIDEO,a1
        add.w d0,a1
        move.w (a0)+,d0
.more:  move.w (a0)+,(a1)+
        dbra d0,.more
        bra .set
.shown:
        lea t_title,a0
        bsr print
        lea t_ram,a0
        move.w d6,d7
        bsr verdict
        lea t_vram,a0
        move.w d5,d7
        bsr verdict
        lea t_lockout,a0
        bsr print
        move.b #$20,$EB0D03
        move.b $EB0D01,d0
        bsr letter

        moveq #0,d7
        lea SAVES,a0
        move.w #$7FFF,d0
.save:  move.b d0,(a0)
        addq.l #2,a0
        dbra d0,.save
        lea SAVES,a0
        move.w #$7FFF,d0
.saved: cmp.b (a0),d0
        beq .kept
        moveq #1,d7
.kept:  addq.l #2,a0
        dbra d0,.saved
        lea t_saves,a0
        bsr verdict
        lea t_fill,a0
        move.w d4,d7
        bsr verdict
        lea t_picture,a0
        move.w d3,d7
        bsr verdict
        bsr small
        lea t_dma,a0
        bsr verdict

; the interrupts
        move.w #$0080,SYSTEM+$10
        move.w #$2000,sr
        lea t_timer,a0
        bsr print
        bsr frame
        clr.w TIMERS
        move.w #9,SYSTEM+$16    ; ten times 1024 clocks
        move.w #$A201,SYSTEM+$14
        bsr ten
        move.w TIMERS,d0
        clr.w SYSTEM+$14
        bsr hex4
        lea t_lines,a0
        bsr print
        move.w #$0090,SYSTEM+$10
        clr.w LINES
        bsr ten
        move.w LINES,d0
        move.w #$0080,SYSTEM+$10
        bsr hex4
        lea t_raster,a0
        bsr print
        move.w #$8064,VIDEO+$0A
        clr.w RASTERS
        bsr ten
        move.w RASTERS,d0
        clr.w VIDEO+$0A
        bsr hex4

; the sound
        lea t_sound,a0
        bsr print
        lea vectors,a0             ; the lower byte first
        lea SOUND+$FFFA,a1
        moveq #5,d0
.vector: move.b (a0)+,(a1)+
        dbra d0,.vector
        move.w #$000B,SYSTEM+$1C
        bsr frame
        bsr frame
        clr.w ANSWERS
        move.b #$5A,SOUND+$404
.wait:  cmp.w #2000,TICKS
        bcc .heard
        tst.w ANSWERS
        beq .wait
.heard: move.b ANSWERS+1,d0
        bsr hex2
        moveq #32,d0
        bsr letter
        bsr frame
        move.b SOUND+$210,d2
        moveq #5,d3
.sixty: bsr ten
        dbra d3,.sixty
        move.b SOUND+$210,d0
        sub.b d2,d0
        bsr hex2
        moveq #32,d0
        bsr letter
        move.w #1,SYSTEM+$0A    ; a call
        move.b #1,SOUND+$405    ; and the stream
        bsr ten
        move.b SOUND+$213,d0
        bsr hex2
        moveq #32,d0
        bsr letter
        move.b SOUND+$214,d0
        bsr hex2
        move.b SOUND+$201,d0
        and.b #$20,d0           ; L
        bne .wide
        move.w #$02FF,VIDEO+8
.wide:

; the controllers, for ever
        lea t_pads,a0
        bsr print
.pads:  bsr frame
        bsr move
        move.w #6,COLUMN
        move.l #LOG+$400,LOGAT
        lea SEEN,a2
        move.w SOUND+$200,d0
        bsr pad
        moveq #32,d0
        bsr letter
        move.w SOUND+$202,d0
        bsr pad
        cmp.l #$FFF0FFF0,SEEN
        bne .pads
        lea t_all,a0
        bsr print
.done:  bsr frame
        bsr move
        bra .done
pad:    move.w d0,d1
        not.w d1
        or.w d1,(a2)+
        bra hex4

; the first sprite goes to the right, and the one that masks comes and goes
move:   move.w TICKS,d0
        and.w #63,d0
        add.w #$2800+176,d0
        move.w d0,OBJECT+4
        move.w TICKS,d0
        and.w #64,d0
        beq .off
        move.w #$5600,d0
.off:   move.w d0,OBJECT+62
        rts

; ---- the transfers ----
; to the picture's memory, by the eight words at A0
transfer:
        lea VIDEO+$10,a1
        moveq #7,d0
.next:  move.w (a0)+,(a1)+
        dbra d0,.next
        rts

; four of the other kind, to COPY: up, both down, to the same eight words, and one word many times. D7 is 1 if one is
; wrong.
small:  moveq #0,d7
        lea copies,a3
        moveq #3,d3
.next:  lea SYSTEM+$20,a1
        moveq #5,d0
.set:   move.w (a3)+,(a1)+
        dbra d0,.set
        lea COPY,a2
        moveq #7,d0
.check: move.w (a3)+,d1
        cmp.w (a2)+,d1
        beq .same
        moveq #1,d7
.same:  dbra d0,.check
        dbra d3,.next
        rts

; ---- what is used above ----
ten:    move.w d1,-(sp)
        moveq #9,d1
.next:  bsr frame
        dbra d1,.next
        move.w (sp)+,d1
        rts
frame:  move.w d0,-(sp)
        move.w TICKS,d0
.wait:  cmp.w TICKS,d0
        beq .wait
        move.w (sp)+,d0
        rts

; a line's end is 10
print:  move.b (a0)+,d0
        beq .done
        cmp.b #10,d0
        bne .letter
        bsr log
        addq.w #1,ROW
        move.w #1,COLUMN
        bra print
.letter: bsr letter
        bra print
.done:  rts
letter: bsr log
        and.w #$FF,d0
        lea TEXT,a1
        move.w ROW,d1
        lsl.w #6,d1
        add.w COLUMN,d1
        addq.w #1,COLUMN
        add.w d1,d1
        add.w d1,a1
        move.w d0,(a1)
        rts
log:    move.l a1,-(sp)
        move.l LOGAT,a1
        move.b d0,(a1)+
        move.l a1,LOGAT
        move.l (sp)+,a1
        rts
verdict:
        bsr print
        lea t_good,a0
        tst.w d7
        beq print
        lea t_bad,a0
        bra print
hex4:   move.w d0,-(sp)
        lsr.w #8,d0
        bsr hex2
        move.w (sp)+,d0
hex2:   move.w d0,-(sp)
        lsr.w #4,d0
        bsr .digit
        move.w (sp)+,d0
.digit: and.w #15,d0
        cmp.w #10,d0
        bcs .low
        addq.w #7,d0
.low:   add.w #48,d0
        bra letter

timer:  addq.w #1,TIMERS
        rte
line:   addq.w #1,LINES
        rte
raster: addq.w #1,RASTERS
        rte
answer: move.w SYSTEM+$0C,ANSWERS
        rte
blank:  addq.w #1,TICKS
        rte
fault:  lea t_fault,a0
        bsr print
.stop:  bra .stop

vectors: db $10,$10,$10,$10,$10,$10     ; build.py puts them here
; how many less one, to where, its step, from where, its step, and how
fills:  dwbe $FFFF,$00F4,0,1,0,0,0,$8100
parts:  dwbe $03FF,$00F4,$0000,1,0,$3000,1,$8000
        dwbe $01FF,$0000,$4000,1,0,$3800,1,$E000
        dwbe $35FF,$0001,$0000,1,0,$4000,1,$E000
; from where, to where, how many less one, how, and what is there afterwards
copies: dwbe 0,eight,COPY>>16,COPY&$FFFF,7,$9000,1,2,3,4,5,6,7,8
        dwbe 0,eight+14,COPY>>16,(COPY+14)&$FFFF,7,$9600,1,2,3,4,5,6,7,8
        dwbe 0,eight,COPY>>16,COPY&$FFFF,11,$9100,9,10,11,12,5,6,7,8
        dwbe 0,eight+4,COPY>>16,COPY&$FFFF,6,$8000,3,3,3,3,3,3,3,8
eight:  dwbe 1,2,3,4,5,6,7,8,9,10,11,12

; the place, how many less one, and these
registers:
        dwbe $20,3,$5400,8,0,0
        dwbe $100,7,$4660,$4100,0,0,$4000,$1000,$5900,0
        dwbe $120,7,$6620,$0800,0,0,$4400,$1000,0,$5A00
        dwbe $140,7,$0620,0,0,0,$4800,0,0,0
        dwbe $160,7,$E62C,0,0,0,$4C00,0,0,0
        dwbe $180,15,$2202,0,$FD,$E400,0,$2A80,444,256,$FF00,444,$5000,$1000,0,0,0,0
        dwbe $1D0,7,$0510,$5800,0,0,$202F,$5A90,0,0
        dwbe $1F0,0,1
        dwbe $08,0,$01FF
        dwbe $FFFF

t_title: db "VITRINE SUPER A'CAN TEST",10,0
t_ram:  db 10,"RAM         ",0
t_vram: db 10,"VRAM        ",0
t_lockout: db 10,"LOCKOUT     ",0
t_saves: db 10,"SAVES       ",0
t_fill: db 10,"FILL        ",0
t_picture: db 10,"PICTURE DMA ",0
t_dma:  db 10,"DMA         ",0
t_timer: db 10,"TIMER       ",0
t_lines: db 10,"LINES       ",0
t_raster: db 10,"RASTER      ",0
t_sound: db 10,"SOUND ",0
t_pads: db 10,"PADS ",0
t_all:  db 10,"ALL SEEN",0
t_good: db "GOOD",0
t_bad:  db "BAD",0
t_fault: db 10,"FAULT",0

        org $2000               ; what the console's ROM looks for
        dwbe $A5BB,$B36E
