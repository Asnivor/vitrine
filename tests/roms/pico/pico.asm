; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test book for the Sega Pico, 8K. It tests the RAM, tells the version, plays a sound through the voice's
; queue, half of it from the queue's interrupt, counts the picture's line interrupts, which come at level 5 here, and then shows the keys, the pen's place and the page, for ever. The
; page is in the RAM as bytes as well.
        cpu 68000
DATA    equ $C00000
CTRL    equ $C00004
TONES   equ $C00011
IO      equ $800000
VARS    equ $FF8000
TICKS   equ VARS
PLACE   equ VARS+4
ASKED   equ VARS+6              ; the voice's interrupts that brought it more
LEFT    equ VARS+8              ; words of its message still to go
LINES   equ VARS+10             ; the lines' interrupts since the last blank
LINES1  equ VARS+12             ; and in the picture before
LOG     equ $FF9000
STACK   equ $FFFF00
PLANE   equ $C000

        org 0
        dwbe STACK>>16,STACK&$FFFF
        dwbe 0,start
        dwbe 0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault
        dwbe 0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault
        dwbe 0,fault,0,fault,0,none,0,none,0,none,0,voice,0,fault,0,line,0,blank,0,none
        dwbe 0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault
        dwbe 0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault
        dwbe 0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault
        dwbe 0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault
        org $100
        db "SEGA PICO       "
        db "(C)VITR 2026.DEC"
        db "VITRINE TEST BOOK                               "
        db "VITRINE TEST BOOK                               "
        db "GM 00000000-00"
        dwbe 0
        db "                "
        dwbe 0,0,0,$1FFF,$FF,0,$FF,$FFFF
        ds 64,32
        db "JUE             "

start:  move.w #$2700,sr
        move.b #'S',IO+$19
        move.b #'E',IO+$1B
        move.b #'G',IO+$1D
        move.b #'A',IO+$1F
; the RAM, without a stack: every word with its own address
        moveq #0,d7
        lea $FF0000,a0
.fill:  move.w a0,(a0)+
        cmpa.l #$1000000,a0
        bne .fill
        lea $FF0000,a0
.check: move.w (a0),d0
        cmp.w a0,d0
        beq .same
        moveq #1,d7
.same:  clr.w (a0)+
        cmpa.l #$1000000,a0
        bne .check
        lea STACK,sp
        move.b #$9F,TONES
        move.b #$BF,TONES
        move.b #$DF,TONES
        move.b #$FF,TONES
        lea text_mode,a0
        bsr registers
        bsr clear_vram
        move.l #$C0000000,CTRL
        move.w #$000,DATA
        move.w #$EEE,DATA
        move.l #$40000010,CTRL
        move.l #0,DATA
        bsr load_font
        move.w #$2000,sr
        lea t_title,a0
        bsr print
        lea t_ram,a0
        bsr verdict
        lea t_version,a0
        bsr print
        move.b IO+1,d0
        bsr hex2

; ---- an interrupt every eighth line ----
        lea t_lines,a0
        bsr print
        move.w #$8A07,CTRL
        move.w #$8014,CTRL
        moveq #3,d1
.frame: move.w TICKS,d0
.same8: cmp.w TICKS,d0
        beq .same8
        dbra d1,.frame
        move.w #$8004,CTRL
        move.w LINES1,d0
        bsr hex2

; ---- the voice ----
        lea t_queue,a0
        bsr print
        move.w #$8000,IO+$12    ; the queue emptied
        move.b IO+$11,d0
        bsr hex2
        moveq #32,d0
        bsr letter
        move.w #40,LEFT
        move.w #$0800,IO+$12
        move.w #$4800,IO+$12
        move.w #$005F,IO+$10    ; a byte that isn't used, and a block at 10 kHz
        move.w #$FF77,IO+$10    ; of 256 nibbles: 128 bytes, more than fit at once
        moveq #22,d1
.first: move.w #$77FF,IO+$10
        dbra d1,.first
        move.b IO+$11,d0
        bsr hex2
        lea t_busy,a0
        bsr print
        move.w IO+$12,d0
        bsr hex4
.wait:  cmp.w #1,ASKED          ; the interrupt brings the rest
        blt .wait
        lea t_waited,a0
        bsr print
        move.w TICKS,d0
        bsr hex4
.speak: btst #7,IO+$12
        beq .speak
        lea t_silent,a0
        bsr print
        move.w ASKED,d0
        bsr hex4
        moveq #32,d0
        bsr letter
        move.b IO+$11,d0
        bsr hex2
        move.b #$8E,TONES       ; and a tone
        move.b #$0F,TONES
        move.b #$96,TONES

; ---- the keys, the pen and the page ----
.look:  move.w TICKS,d0
.blank: cmp.w TICKS,d0
        beq .blank
        move.w #$684,PLACE
        lea t_keys,a0
        bsr print
        move.b IO+3,d0
        bsr hex2
        lea t_pen,a0
        bsr print
        move.b IO+5,d0
        bsr hex2
        move.b IO+7,d0
        bsr hex2
        moveq #32,d0
        bsr letter
        move.b IO+9,d0
        bsr hex2
        move.b IO+11,d0
        bsr hex2
        lea t_page,a0
        bsr print
        move.b IO+13,d0
        bsr hex2
        move.w #$2700,sr
        move.l #$00000003,CTRL
        lea LOG,a0
        move.w #64*28-1,d0
.log:   move.w DATA,d1
        move.b d1,(a0)+
        dbra d0,.log
        move.w #$2000,sr
        bra .look

; half the queue is free: as much of the rest as fits, and after the last of it the end
voice:  tst.w LEFT
        beq .none
        movem.l d0-d1/a0,-(sp)
        addq.w #1,ASKED
        moveq #0,d0
        move.b IO+$11,d0
        lsr.w #1,d0
        cmp.w LEFT,d0
        bls .fits
        move.w LEFT,d0
.fits:  sub.w d0,LEFT
        subq.w #1,d0
.more:  move.w #$77FF,IO+$10
        dbra d0,.more
        tst.w LEFT
        bne .done
        move.w #0,IO+$10
.done:  movem.l (sp)+,d0-d1/a0
.none:  rte
line:   addq.w #1,LINES
        rte
blank:  addq.w #1,TICKS
        move.w LINES,LINES1
        clr.w LINES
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

        include "../megadrive/text.asm"

t_title: db 10,"VITRINE PICO TEST",0
t_ram:  db 10,10,"RAM 64K        ",0
t_version: db 10,"VERSION        ",0
t_lines: db 10,"LINES, LEVEL 5 ",0
t_queue: db 10,"VOICE QUEUE    ",0
t_busy: db 10,"IT SPEAKS      ",0
t_waited: db 10,"ASKED AT       ",0
t_silent: db 10,"TIMES ASKED    ",0
t_keys: db "KEYS           ",0
t_pen:  db 10,"PEN            ",0
t_page: db 10,"PAGE           ",0
t_good: db "GOOD",0
t_bad:  db "BAD",0
        align 2
text_mode:
        dwbe $8004,$8174,$8230,$8300,$8407,$8554,$8700,$8AFF,$8B00,$8C81,$8D2B,$8F02,$9001,$9100,$9200,0
font:   font 8
