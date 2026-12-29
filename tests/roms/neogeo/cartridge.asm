; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test cartridge for the Neo Geo; build.py puts it together with its sound program, letters, tiles and
; samples. It says:
;   RAM, COLOURS, PICTURE, CARD  what it wrote is there again: in both banks of colours, in all of the picture's memory
;   LOOPS       in a frame
;   TIMER       the video chip's: its interrupts in a frame, one each 32 lines
;   LINE        the counter's lines when the blank begins, and when the timer comes
;   SOUND       the answers of the Z80: its RAM, its windows, the YM2610's timer in 32 frames
;   LINES       the controllers' and the switches', until every one has been seen
; Below are sprites: as they are, turned, shrunk both ways, joined, moving by themselves, and one that is higher than its
; tiles. The colour behind changes in the middle of the picture, by the timer.
        cpu 68000
PORT1   equ $300000
SOUND   equ $320000
PORT2   equ $340000
STATUS  equ $380000
VADDR   equ $3C0000
VDATA   equ $3C0002
VSTEP   equ $3C0004
VMODE   equ $3C0006
VTIMEH  equ $3C0008
VTIMEL  equ $3C000A
VACK    equ $3C000C
COLORS  equ $400000
CARD    equ $800000
VARS    equ $100000
TICKS   equ VARS                ; the blank's interrupts
TIMES   equ VARS+2              ; the timer's
TIMES1  equ VARS+4              ; and in the last frame
BLANKAT equ VARS+6              ; the counter at the blank
TIMEAT  equ VARS+8              ; and at the timer's first
PLACE   equ VARS+10             ; where the next letter goes
LOGAT   equ VARS+12
SEEN    equ VARS+16             ; the controllers' lines that were on
LOG     equ $100100

        org 0
        dwbe $0010,$F300,$00C0,$0402
        dwbe 0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault
        dwbe 0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault
        dwbe 0,fault,0,fault,0,none,0,blank,0,times,0,cold
        ds $78
        org $100
        db "NEO-GEO",0
        dwbe 0,0,$4000,0
        org $122
        jmp start
        ds $40

start:  lea $10F300,sp
        move.w d7,d6
        lea VARS,a0
        move.w #$3BFF,d0                ; all below the stack: the test before left its numbers there
.clear: clr.l (a0)+
        dbra d0,.clear
        move.l #LOG,LOGAT
        move.w #2,PLACE
        move.w #1,VSTEP
        move.w #$1000,VMODE             ; the pictures that move: every 17 frames
        move.w #0,VTIMEH
        move.w #0,VTIMEL

; the picture's memory: first a number for every word, then the same back
        moveq #0,d7
        move.w #0,VADDR
        move.w #$87FF,d1
.vfill: move.w d1,VDATA
        dbra d1,.vfill
        move.w #$8000,VADDR             ; the step stays in one half
        move.w #$07FF,d1
.vhigh: move.w d1,VDATA
        dbra d1,.vhigh
        moveq #0,d2
.vread: move.w d2,VADDR
        nop
        nop
        move.w VDATA,d0
        move.w #$07FF,d1                ; the first 800h words were written twice: the address went round
        sub.w d2,d1
        cmp.w #$0800,d2
        bcs .low
        move.w #$87FF,d1
        sub.w d2,d1
.low:   cmp.w d1,d0
        beq .vsame
        moveq #1,d7
.vsame: addq.w #1,d2
        cmp.w #$8000,d2
        bne .vread
        move.w d7,-(sp)
; empty it: the letters' map with spaces, sprites without a height
        move.w #0,VADDR
        move.w #$6FFF,d1
.vzero: move.w #0,VDATA
        dbra d1,.vzero
        move.w #$04FF,d1
.vmap:  move.w #$0020,VDATA
        dbra d1,.vmap
        move.w #$8000,VADDR
        move.w #$05FF,d1
.vtop:  move.w #0,VDATA
        dbra d1,.vtop

; the colours: both banks
        moveq #0,d7
        move.b #1,$3A000F               ; the second
        moveq #0,d2
        bsr fill_colors
        move.b #1,$3A001F               ; the first
        move.w #$5555,d2
        bsr fill_colors
        move.w #$5555,d2
        bsr check_colors
        move.b #1,$3A000F
        moveq #0,d2
        bsr check_colors
        move.w d7,-(sp)
        moveq #0,d2                     ; the second bank: all of one colour
        bsr all_blue
        move.b #1,$3A001F
        lea colors,a0
        lea COLORS,a1
        move.w #colors_end-colors-1,d0
.pal:   move.b (a0)+,d1                 ; words, by bytes from two
        lsl.w #8,d1
        move.b (a0)+,d1
        move.w d1,(a1)+
        subq.w #1,d0
        dbra d0,.pal
        move.w #$0113,$401FFE
        move.w #7,VACK
        move.w #$2000,sr

        lea t_title,a0
        bsr print
        lea t_ram,a0
        move.w d6,d7
        bsr verdict
        lea t_colors,a0
        move.w (sp)+,d7
        bsr verdict
        lea t_picture,a0
        move.w (sp)+,d7
        bsr verdict

; the card: it can be written only when it is unlocked
        moveq #0,d7
        move.b #1,$3A0015               ; locked
        move.b #0,CARD+1
        move.b #1,$3A0005               ; open
        move.b #1,$3A0017
        lea CARD+1,a0
        move.w #$7FF,d0
.cfill: move.b d0,(a0)
        addq.l #2,a0
        dbra d0,.cfill
        move.b #1,$3A0015
        move.b #0,CARD+1
        lea CARD,a0
        move.w #$7FF,d0
.cread: move.w (a0)+,d1
        cmp.b d0,d1
        beq .csame
        moveq #1,d7
.csame: dbra d0,.cread
        lea t_card,a0
        bsr verdict

; time
        lea t_loops,a0
        bsr print
        bsr frame
        moveq #0,d2
        move.w TICKS,d1
.loop:  addq.w #1,d2
        cmp.w TICKS,d1
        beq .loop
        move.w d2,d0
        bsr hex4
; the timer: 32 lines of 384 dots, begun again at each end, and with the blank
        move.w #0,VTIMEH
        move.w #32*384-1,VTIMEL
        move.w #$10F0,VMODE
        bsr frame
        bsr frame
        lea t_timer,a0
        bsr print
        move.w TIMES1,d0
        bsr hex4
        lea t_line,a0
        bsr print
        move.w BLANKAT,d0
        lsr.w #7,d0
        bsr hex4
        moveq #32,d0
        bsr letter
        move.w TIMEAT,d0
        lsr.w #7,d0
        bsr hex4

; the Z80
        lea t_sound,a0
        bsr print
        moveq #1,d0
        bsr ask
        bsr letter
        moveq #32,d0
        bsr letter
        moveq #2,d0
        bsr ask
        bsr hex2
        moveq #32,d0
        bsr letter
        moveq #3,d0
        bsr ask
        moveq #31,d2
.waits: bsr frame
        dbra d2,.waits
        moveq #3,d0
        bsr ask
        bsr hex2
        moveq #4,d0
        bsr ask

        bsr sprites

; the controllers, for ever
        lea t_lines,a0
        bsr print
.pads:  bsr frame
        move.w #$7000+10*32+13,PLACE
        lea SEEN,a2
        move.b PORT1,d0
        bsr pad
        move.b PORT2,d0
        bsr pad
        move.b STATUS,d0
        or.b #$F0,d0
        bsr pad
        cmp.l #$FFFF0F00,SEEN
        bne .pads
        lea t_all,a0
        bsr print
.done:  bsr frame
        bra .done
pad:    move.b d0,d1
        not.b d1
        or.b d1,(a2)+
        move.l LOGAT,-(sp)              ; not into the log
        bsr hex2
        moveq #32,d0
        bsr letter
        move.l (sp)+,LOGAT
        rts

; ---- what is used above ----
fill_colors:
        lea COLORS,a0
        move.w #$FFF,d0
.each:  move.w d2,(a0)+
        add.w #$1235,d2
        dbra d0,.each
        rts
check_colors:
        lea COLORS,a0
        move.w #$FFF,d0
.each:  move.w (a0)+,d1
        cmp.w d2,d1
        beq .same
        moveq #1,d7
.same:  add.w #$1235,d2
        dbra d0,.each
        rts
all_blue:
        lea COLORS,a0
        move.w #$FFF,d0
.each:  move.w #$000F,(a0)+
        dbra d0,.each
        rts

; a command, and the answer to it, which isn't the one before
ask:    move.b d0,SOUND
        moveq #1,d1
.wait:  bsr frame
        dbra d1,.wait
        move.b SOUND,d0
        rts

frame:  move.w TICKS,-(sp)
.wait:  move.w TICKS,d0
        cmp.w (sp),d0
        beq .wait
        addq.l #2,sp
        rts

; the map goes down first; a line's end is 13
print:  move.b (a0)+,d0
        beq .done
        cmp.b #10,d0
        bne .letter
        bsr log
        move.w PLACE,d0
        and.w #31,d0
        add.w #$7000+2*32+1,d0
        move.w d0,PLACE
        bra print
.letter: bsr letter
        bra print
.done:  rts
letter: bsr log
        move.w PLACE,VADDR
        and.w #$FF,d0
        or.w #$1000,d0
        move.w d0,VDATA
        add.w #32,PLACE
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
        lsr.b #4,d0
        bsr digit
        move.w (sp)+,d0
digit:  and.w #15,d0
        cmp.w #10,d0
        blt .low
        addq.w #7,d0
.low:   add.w #48,d0
        bra letter

; ---- the interrupts ----
blank:  move.w VMODE,BLANKAT
        move.w #4,VACK
        addq.w #1,TICKS
        move.w TIMES,TIMES1
        clr.w TIMES
        move.w #$0113,$401FFE
        rte
times:  tst.w TIMES
        bne .later
        move.w VMODE,TIMEAT
.later: move.w #2,VACK
        addq.w #1,TIMES
        cmp.w #6,TIMES
        bne .same
        move.w #$2131,$401FFE           ; the colour behind, from here on
.same:  rte
cold:   move.w #1,VACK
none:   rte
fault:  move.w #$4F00,$401FFE
        bra fault

; ---- the sprites: number, tiles in a row down, and the four words of their places ----
sprites:
        lea table,a0
.each:  move.w (a0)+,d1                 ; the sprite
        beq .done
        move.w d1,d0
        lsl.w #6,d0
        move.w d0,VADDR
        move.w (a0)+,d2                 ; its tile, and how they are drawn
        move.w (a0)+,d3
        moveq #31,d0
.tiles: move.w d2,VDATA
        move.w d3,VDATA
        dbra d0,.tiles
        move.w #$200,VSTEP
        add.w #$8000,d1
        move.w d1,VADDR
        move.w (a0)+,VDATA              ; how much is left of it
        move.w (a0)+,VDATA              ; its top and height
        move.w (a0)+,VDATA              ; its left
        move.w #1,VSTEP
        bra .each
.done:  rts
TOP     equ (496-176)*128
TOP2    equ (496-200)*128
table:  dwbe 1,1,$0200,$0FFF,TOP+1,24*128
        dwbe 2,1,$0201,$0FFF,TOP+1,44*128       ; turned across, down, and both
        dwbe 3,1,$0202,$0FFF,TOP+1,64*128
        dwbe 4,1,$0203,$0FFF,TOP+1,84*128
        dwbe 5,1,$0300,$07FF,TOP+1,104*128      ; half as wide, half as high, both
        dwbe 6,1,$0300,$0F7F,TOP+1,116*128
        dwbe 7,1,$0300,$077F,TOP+1,136*128
        dwbe 8,2,$0200,$0FFF,TOP+2,152*128      ; two that are joined to it
        dwbe 9,2,$0300,$0BFF,$40,0
        dwbe 10,2,$0400,$03FF,$40,0
        dwbe 11,8,$0308,$0FFF,TOP+1,204*128     ; eight pictures, and four
        dwbe 12,8,$0404,$0FFF,TOP+1,224*128
        dwbe 13,1,$0400,$0F1F,TOP2+$21,248*128  ; higher than its tiles: the same over and over
        dwbe 14,1,$0300,$0FFF,TOP+1,504*128     ; over the left edge
        dwbe 0

t_title: db 10,"VITRINE NEO GEO TEST",10,0
t_ram:  db 10,"RAM     ",0
t_colors: db 10,"COLOURS ",0
t_picture: db 10,"PICTURE ",0
t_card: db 10,"CARD    ",0
t_loops: db 10,"LOOPS   ",0
t_timer: db 10,"TIMER   ",0
t_line: db 10,"LINE    ",0
t_sound: db 10,"SOUND   ",0
t_lines: db 10,"LINES",0
t_all:  db "ALL SEEN",0
t_good: db "GOOD",0
t_bad:  db "BAD",0
        align 2
; the letters' set at 16, and the tiles' three from 32 on: the first of a set is never shown
colors: ds 32
        dwbe $8000,$7FFF
        ds 28
        dwbe $8000,$4F00,$20F0,$100F,$6FF0,$30FF,$5F0F,$7FFF,$0888,$2F80,$4808,$1088,$0444,$0CCC,$2084,$4840
        dwbe $8000,$4100,$4200,$4300,$4400,$4500,$4600,$4700,$4800,$4900,$4A00,$4B00,$4C00,$4D00,$4E00,$4F00
        dwbe $8000,$0111,$0222,$0333,$0444,$0555,$0666,$0777,$0888,$0999,$0AAA,$0BBB,$0CCC,$0DDD,$0EEE,$7FFF
colors_end:
