; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our own ROM for the Atari ST, STE, Mega ST and Mega STE and the STacy. It finds the memory's size with the MMU and tests
; it, shows the colour monitor's two modes or the monochrome one, times a loop by the frames' interrupt, counts the
; 68901's timers, and tries the blitter, the clock, the disk controller, the keyboard's processor and the sound. The words
; are in ASCII from $1000 on, 80 to a row.

CONFIG  equ $FFFF8001
CLOCK   equ $FFFFFC21
VARS    equ $800
WORDS   equ $1000
COLUMNS equ 80
BUFFER  equ $2000
STACK   equ $8000
SCREEN  equ $10000

rom:    bra start               ; (what is taken for the stack)
        dwbe start>>16,start&$FFFF

; ---- the memory: the largest arrangement of which every half megabyte keeps a word of its own ----
start:  move.w #$2700,sr
        lea sizes,a3
.size:  move.w (a3)+,d0
        move.b d0,CONFIG
        movea.l (a3)+,a1        ; its end
        movea.l a1,a0
.mark:  suba.l #$40000,a0
        move.l a0,$100(a0)
        cmpa.l #0,a0
        bne .mark
.look:  cmpa.l $100(a0),a0
        bne .size
        adda.l #$40000,a0
        cmpa.l a1,a0
        bne .look
        moveq #0,d7
        lea 8,a0
        move.l #132,d4
        cmpa.l #$100000,a1      ; not all of a large one
        bcs .test
        move.l #1028,d4
.test:  lea .tested,a6
        bra ramtest
.tested: lea STACK,sp
        move.w d7,-(sp)
        move.l a1,-(sp)
        moveq #0,d7
        lea VARS,a0
.clear: clr.l (a0)+
        cmpa.l #WORDS,a0
        bne .clear
.blank: move.l #$20202020,(a0)+
        cmpa.l #WORDS+25*COLUMNS,a0
        bne .blank

; ---- the picture ----
        lea SCREEN,a0
        move.w #7999,d0
.dark:  clr.l (a0)+
        dbra d0,.dark
        move.b #SCREEN>>16,VIDEO+1
        move.b #hi(SCREEN),VIDEO+3
        move.b #2,SYNC
        bsr start_interrupts
        lea colours,a0
        lea PALETTE,a1
        moveq #15,d0
.colour: move.w (a0)+,(a1)+
        dbra d0,.colour
        btst #7,MFP+1
        bne .colours
        move.b #1,MONO
        move.b #2,MODE
        move.w #0,PALETTE       ; white on black
        bra .words
.colours: move.b #0,MODE        ; sixteen colours, with the STE's finer ones below
        lea SCREEN,a0
        moveq #0,d1
.bar:   move.w d1,d0
        moveq #3,d2
.plane: clr.w (a0)
        lsr.w #1,d0
        bcc .zero
        move.w #$FFFF,(a0)
.zero:  addq.l #2,a0
        dbra d2,.plane
        addq.w #1,d1
        cmp.w #20,d1
        bne .same
        moveq #0,d1
.same:  cmpa.l #SCREEN+32000,a0
        bne .bar
        moveq #40,d0
        bsr wait
        lea PALETTE,a1
        moveq #0,d0
        moveq #15,d1
.finer: move.w d0,(a1)+
        add.w #$0819,d0
        dbra d1,.finer
        moveq #40,d0
        bsr wait
        lea SCREEN,a0
        move.w #7999,d0
.dark2: clr.l (a0)+
        dbra d0,.dark2
        lea colours,a0
        lea PALETTE,a1
        moveq #15,d0
.colour2: move.w (a0)+,(a1)+
        dbra d0,.colour2
        move.w #$000,PALETTE
        move.w #$777,PALETTE+6
        move.b #1,MODE

.words: lea t_title,a0
        moveq #0,d0
        bsr line
        lea t_ram,a0
        moveq #2,d0
        bsr line
        move.l (sp)+,d0
        bsr hex8
        bsr space
        move.w (sp)+,d7
        bsr verdict
        moveq #3,d0
        bsr timing
        moveq #4,d0
        bsr blitter
        lea MEGA+$21,a0         ; the Mega STE's processor at 16 MHz, without and with its cache
        bsr probe
        tst.w d0
        bne .slow
        lea t_fast,a0
        bsr print
        move.b #2,MEGA+$21
        bsr count
        move.b #3,MEGA+$21
        bsr count
        move.b #0,MEGA+$21
.slow:  moveq #5,d0
        bsr disk
        lea t_clock,a0
        moveq #6,d0
        bsr line
        lea CLOCK+$1A,a0        ; its thirteen digits, the years first
        moveq #12,d1
.digit: subq.l #2,a0
        move.b (a0),d0
        bsr hex1
        dbra d1,.digit
        moveq #7,d0
        bsr keyboard
        moveq #8,d0
        bsr notes
        moveq #9,d0
        bsr samples
        lea t_sync,a0
        moveq #10,d0
        bsr line
        bsr standstill
        lea t_video,a0          ; what the picture's registers keep of FF, the STE's own among them
        bsr print
        lea registers,a2
        move.l #.refused,RESUME
        move.l sp,SAVED
.register: move.w (a2)+,d2
        beq .colour3
        movea.w d2,a1
        move.b (a1),d3
        move.b #$FF,(a1)
        move.b (a1),d0
        move.b d3,(a1)
        bsr hex2
        bsr space
        bra .register
.refused: lea t_refused,a0      ; a bus error: the Mega ST's chips have fewer addresses that nothing answers
        bsr print
        bra .register
.colour3: move.w #0,PALETTE+4   ; and a colour of one byte
        move.b #$25,PALETTE+4
        move.w PALETTE+4,d0
        and.w #$777,d0
        bsr hex4
        lea SCREEN+130*160,a0   ; (which is line 260 in monochrome)
.fill:  move.l a0,d0
        lsr.w #3,d0
        mulu #75,d0
        move.w d0,(a0)+
        cmpa.l #SCREEN+32000,a0
        bne .fill
        lea t_ready,a0
        moveq #11,d0
        bsr line
        bra keys

count:  bsr space
        moveq #1,d0
        bsr wait
        move.w FRAMES,d1
        moveq #0,d0
.count: addq.l #1,d0
        cmp.w FRAMES,d1
        beq .count
        bra hex4

; How long the picture's address stands at the screen's start before the first line takes from it: from the vertical sync,
; three lines before the frame's end
standstill: lea VIDEO+9,a0
        move.b -6(a0),d1        ; the start's middle byte: a picture is longer than 256 of them
.moving: tst.b (a0)
        beq .moving
.still: tst.b (a0)
        bne .still
        cmp.b -2(a0),d1
        bne .still
        moveq #0,d0
.stands: addq.l #1,d0
        tst.b (a0)
        beq .stands
        bra hex4

; The STE's two ports, or what is there without them
more_keys:
        move.l #.none,RESUME
        move.l sp,SAVED
        lea .rows,a0
.row:   move.w (a0)+,d1
        beq .none
        move.w d1,$FFFF9202
        move.w $FFFF9200,d0
        bsr hex4
        move.w $FFFF9202,d0
        bsr hex4
        bsr space
        bra .row
.none:  rts
.rows:  dwbe $FFEE,$FFDD,$FFBB,$FF77,0

; the letter D0 at column D1 of row D2: in two planes, or with each line twice
show:   sub.w #' ',d0
        lsl.w #3,d0
        lea font,a0
        adda.w d0,a0
        lea SCREEN,a1
        mulu #1280,d2
        adda.l d2,a1
        tst.b MONO
        bne .mono
        move.w d1,d0
        and.w #$FFFE,d0
        add.w d0,d1             ; pairs of bytes in each plane
        adda.w d1,a1
        moveq #7,d3
.row:   move.b (a0)+,d0
        move.b d0,(a1)
        move.b d0,2(a1)
        lea 160(a1),a1
        dbra d3,.row
        rts
.mono:  adda.w d1,a1
        moveq #7,d3
.twice: move.b (a0)+,d0
        move.b d0,(a1)
        move.b d0,80(a1)
        lea 160(a1),a1
        dbra d3,.twice
        rts

sizes:  dwbe $0A,$40,0, $08,$20,0, $05,$10,0, $04,8,0, 0,4,0
colours: dwbe $000,$700,$070,$770,$007,$707,$077,$777,$333,$733,$373,$773,$337,$737,$377,$555
        include "../common/atari68000.asm"
        include "../common/ram68000.asm"
        include "../common/text68000.asm"
registers: dwbe $820B,$820D,$820F,$8265,0
t_refused: db "-- ",0
t_title: db "VITRINE TESTS THE ATARI ST",0
t_ram:  db "RAM TO ",0
t_clock: db "CLOCK ",0
t_fast: db "  AT 16 MHZ",0
t_sync: db "PICTURE ADDRESS STANDS ",0
t_video: db "  REGISTERS ",0
t_ready: db "READY",0
font:   font 8
