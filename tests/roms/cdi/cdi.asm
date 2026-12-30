; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own ROM for the CD-i players with the first board. It says:
;   RAM, NVRAM  what it wrote is there again: in both planes and the RAM above; in the memory with the battery
;   DATE        what the clock in that memory says
;   USER SR     the status as a program without privileges reads it, which only this 68000 allows
;   BUS ERROR   the word on the stack that tells what kind of exception it was, after reading where nothing is
;   LOOPS       in a picture
;   TIMER       the first timer's counts in a picture, and its interrupts in ten
;   LINES       the answer to whether it is PAL (2) or NTSC (1)
;   DISC        what kind of disc is in, and the text in a sector that the DMA brought
;   SOUND       how many of the memory's two places were played in 50 pictures
;   POINTER     where it is, and the buttons, until all have been seen
; Letters are in the first plane. The second behind them has a delta-coded picture, whose colours the list after each line
; changes, with a darker window made by a matte. The cursor is where the pointer is.
        cpu 68000
VARS    equ $500000
TICKS   equ VARS                ; pictures
FIRED   equ VARS+2              ; the timer's interrupts
SECTORS equ VARS+4              ; the CDIC's, with a sector
SOUNDS  equ VARS+6              ; and those after a sound
DBUF    equ VARS+8              ; its data register at the last sector
BACK    equ VARS+12             ; where a bus error goes on
FRAME   equ VARS+16             ; and its frame's kind
PLACE   equ VARS+20             ; where the next letter goes
ROW     equ VARS+24
LOGAT   equ VARS+28
PACKET  equ VARS+32             ; the pointer's four bytes
SEEN    equ VARS+36
LINES   equ VARS+38
LOG     equ VARS+$100
HEAP    equ $510000
DOTS    equ $8000
LISTA   equ $1000
LISTB   equ $201000
DOTSB   equ $206000
WIDE    equ 384
CDIC    equ $300000
SLAVE   equ $310000
NVRAM   equ $320000
CSR2    equ $4FFFE0
DCR2    equ $4FFFE2
CSR1    equ $4FFFF0
DCR1    equ $4FFFF2
LIR     equ $80001001
TIMER   equ $80002020
RELOAD  equ $80002022
COUNT   equ $80002024
LEVELS  equ $80002045
DMA     equ $80004000

        org $400000
        dwbe 0,$1500,$0040,$0008
start:  move.w #$2700,sr
        lea $7FF00,sp
        lea 8,a0                        ; every exception
        move.w #253,d0
.vec:   move.l #fault,(a0)+
        dbra d0,.vec
        move.l #berr,$8
        move.l #trap,$80
        move.l #pointer,$68
        move.l #picture,$EC
        move.l #timer,$F0
        move.l #disc,$140

; the memories: every sixtieth byte's long word with its own address
        moveq #0,d7
        lea $1000,a0
        move.l #$7F000,d1
        bsr fill
        lea $200000,a0
        move.l #$27FFC0,d1
        bsr fill
        lea $500000,a0
        move.l #$57FFC0,d1
        bsr fill
        lea $1000,a0
        move.l #$7F000,d1
        bsr check
        lea $200000,a0
        move.l #$27FFC0,d1
        bsr check
        lea $500000,a0
        move.l #$57FFC0,d1
        bsr check
        move.w d7,-(sp)

        lea VARS,a0
        move.w #$7F,d0
.vars:  clr.l (a0)+
        dbra d0,.vars
        move.l #LOG,LOGAT
        lea DOTS,a0
        move.w #WIDE*280/4-1,d0
.dots:  clr.l (a0)+
        dbra d0,.dots
        move.l #DOTS+WIDE*8+8,PLACE
        move.l #DOTS+WIDE*8+8,ROW

; is it PAL or NTSC?
        move.b #$F6,SLAVE+7
        move.b SLAVE+5,d0
        move.b SLAVE+5,d0
        move.b d0,LINES+1
        bsr lists
        move.w #$C300,d0
        cmp.b #1,LINES+1
        bne .pal
        move.w #$E300,d0
.pal:   move.w #$0300,DCR2
        move.w d0,DCR1
        move.b #$30,LIR                 ; the picture's interrupt at level 3
        move.w CSR2,d0
        move.w #$2000,sr
        bsr frame
        bsr frame

        lea t_title,a0
        bsr print
        lea t_ram,a0
        move.w (sp)+,d7
        bsr verdict

; the memory with the battery, on the even addresses
        moveq #0,d7
        lea NVRAM,a0
        move.w #$1FF7,d0
.nfill: move.b d0,(a0)
        addq.l #2,a0
        dbra d0,.nfill
        lea NVRAM,a0
        move.w #$1FF7,d0
.nread: move.b (a0),d1
        cmp.b d0,d1
        beq .nsame
        moveq #1,d7
.nsame: addq.l #2,a0
        dbra d0,.nread
        lea t_nvram,a0
        bsr verdict
        lea t_date,a0
        bsr print
        move.b NVRAM+$3FFE,d0
        bsr hex2
        move.b NVRAM+$3FFC,d0
        bsr hex2
        move.b NVRAM+$3FFA,d0
        bsr hex2

; the processor
        lea t_user,a0
        bsr print
        lea $70000,a0
        move.l a0,usp
        move.w #$0005,sr
        move.w sr,d3
        lea $70100,a0
        move.w sr,(a0)
        trap #0
        move.w d3,d0
        bsr hex4
        moveq #32,d0
        bsr letter
        move.w $70100,d0
        bsr hex4
        lea t_berr,a0
        bsr print
        move.l #.after,BACK
        move.w $600000,d0
        moveq #0,d0
.after: move.w FRAME,d0
        bsr hex4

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
        lea t_timer,a0
        bsr print
        move.w #0,RELOAD
        bsr frame
        move.w COUNT,d2
        bsr frame
        move.w COUNT,d0
        sub.w d2,d0
        bsr hex4
        moveq #32,d0
        bsr letter
        move.w #$FF00,RELOAD
        move.w #$FF00,COUNT
        move.w #0,FIRED
        move.b #$04,LEVELS
        moveq #9,d2
.ten:   bsr frame
        dbra d2,.ten
        move.b #0,LEVELS
        move.w FIRED,d0
        bsr hex4
        lea t_lines,a0
        bsr print
        move.b LINES+1,d0
        bsr hex2

; the disc: its kind, and the seventeenth sector
        lea t_disc,a0
        bsr print
        move.b #$B0,SLAVE+7
        move.b #0,SLAVE+7
        move.b #0,SLAVE+7
        move.w #$2200,sr                ; the answer's interrupt isn't the pointer's
        move.b #0,SLAVE+7
        moveq #19,d2
.answer: bsr frame
        dbra d2,.answer
        move.b SLAVE+7,d0
        move.b SLAVE+7,d0
        move.b SLAVE+7,d0
        move.b SLAVE+7,d1
        move.w #$2000,sr
        bsr hex2
        move.w #$0050,CDIC+$3FFC
        move.w #$0029,CDIC+$3C00
        move.w #$0002,CDIC+$3C02
        move.w #$1600,CDIC+$3C04
        move.w #0,SECTORS
        move.w #$C000,CDIC+$3FFE
        moveq #30,d2
.sector: bsr frame
        tst.w SECTORS
        bne .there
        dbra d2,.sector
.there: move.w #0,CDIC+$3FFE
        moveq #32,d0
        bsr letter
        move.l #HEAP,DMA+12
        move.w #$0400,DMA+10
        move.b #$80,DMA+5
        moveq #4,d0                     ; after the sector's header
        btst #0,DBUF+1
        beq .even
        add.w #$0A00,d0
.even:  move.w d0,CDIC+$3FF8
        move.b #0,HEAP+25
        cmp.l #HEAP+$800,DMA+12
        bne .nodisc
        cmp.l #$01434430,HEAP           ; 1, CD0
        bne .nodisc
        lea HEAP+8,a0
        bsr print
        bra .sound
.nodisc: lea t_none,a0
        bsr print

; two sectors of sound in the CDIC's memory, a square on each side
.sound: lea CDIC+$2800,a1
        bsr tone
        lea CDIC+$3200,a1
        bsr tone
        move.w #0,SOUNDS
        move.w #$2800,CDIC+$3FFA
        moveq #49,d2
.play:  bsr frame
        dbra d2,.play
        move.w #0,CDIC+$3FFA
        lea t_sound,a0
        bsr print
        move.w SOUNDS,d0
        bsr hex4

; the pointer, for ever
        lea t_pointer,a0
        bsr print
        move.l PLACE,a3
.point: bsr frame
        move.l a3,PLACE
        move.l LOGAT,-(sp)              ; not into the log
        move.l PACKET,d2
        move.l d2,d0
        swap d0
        lsr.w #8,d0
        bsr hex2
        move.l d2,d0
        swap d0
        bsr hex2
        move.w d2,d0
        bsr hex4
        move.l (sp)+,LOGAT
        move.l d2,d0                    ; bbbxxx, xxxxxxx, yyy, yyyyyyy
        swap d0
        move.w d0,d1
        lsr.w #8,d1
        move.w d1,d3
        and.w #$30,d3
        or.w d3,SEEN
        and.w #7,d1
        lsl.w #7,d1
        and.w #$7F,d0
        or.w d0,d1
        beq .atleft
        or.w #1,SEEN
.atleft: move.w d2,d0
        lsr.w #8,d0
        lsl.w #7,d0
        and.w #$7F,d2
        or.w d2,d0
        beq .attop
        or.w #2,SEEN
.attop: lsr.w #1,d0                     ; lines of a field
        ext.l d0
        lsl.l #8,d0
        lsl.l #4,d0
        or.w d1,d0
        or.l #$CD000000,d0
        move.l d0,cursor
        cmp.w #$33,SEEN
        bne .point
        lea t_all,a0
        bsr print
.done:  bsr frame
        bra .done

; ---- the lists ----
cursor  equ $404+4*4
lists:  lea list_a,a0
        lea $404,a1
        moveq #40-1,d0
.first: move.l (a0)+,(a1)+
        dbra d0,.first
        move.l #$10000000,$400
        lea list_b,a0
        lea $200404,a1
        moveq #10-1,d0
.second: move.l (a0)+,(a1)+
        dbra d0,.second
        move.l #$10000000,$200400
; after each line: the second plane begins again with other colours; after the hundredth an interrupt
        lea LISTA,a0
        lea LISTB,a1
        moveq #0,d0
.line:  move.l #0,(a0)
        cmp.w #100,d0
        bne .quiet
        move.l #$60000000,(a0)
        move.l #0,4(a0)
.quiet: move.l #$40006000,(a1)
        move.w d0,d1
        lsr.w #1,d1
        add.w #$10,d1
        or.w #$CB00,d1
        move.w d1,4(a1)
        move.w d0,d1
        lsl.w #7,d1
        and.w #$FF00,d1
        add.w #$4000,d1
        move.w d0,d2
        lsr.w #2,d2
        add.w #$60,d2
        move.b d2,d1
        move.w d1,6(a1)
        move.l #0,8(a1)
        lea 64(a0),a0
        lea 64(a1),a1
        addq.w #1,d0
        cmp.w #300,d0
        bne .line
; one line of steps: brighter, darker, bluer
        lea DOTSB,a0
        moveq #63,d0
.up:    move.w #$0101,(a0)+
        dbra d0,.up
        moveq #63,d0
.down:  move.w #$0F0F,(a0)+
        dbra d0,.down
        moveq #63,d0
.blue:  move.w #$1100,(a0)+
        dbra d0,.blue
        rts

list_a: dwbe $2000,LISTA                ; the list for the lines
        dwbe $C000,$0501                ; 8 bits in front, delta coding behind
        dwbe $C180,$0801                ; the first is transparent by its colour
        dwbe $C200,$0000
        dwbe $CD00,$0000                ; the cursor: its place, white, its shape
        dwbe $CE80,$000F
        dwbe $CF00,$8000,$CF01,$C000,$CF02,$E000,$CF03,$F000,$CF04,$F800,$CF05,$FC00,$CF06,$FE00,$CF07,$FF00
        dwbe $CF08,$FF80,$CF09,$FC00,$CF0A,$DC00,$CF0B,$8E00,$CF0C,$0E00,$CF0D,$0700,$CF0E,$0700,$CF0F,$0000
        dwbe $C300,$0000,$C400,$0000,$C700,$0000
        dwbe $8000,$0000,$81FC,$FCFC
        dwbe $DB00,$003F
        dwbe $D800,$0000
        dwbe $D060,$4190,$D160,$FE58    ; the second's weight at dots 400 and 600
        dwbe $D200,$0000
        dwbe $7800,$0000
        dwbe $5000,DOTS
        ds 32
list_b: dwbe $2000,$1000
        dwbe $DC00,$003F
        dwbe $CB10,$8080
        dwbe $7800,$0000
        dwbe $5000,$6000
        ds 32

; ---- what is used above ----
fill:   move.l a0,(a0)
        lea 60(a0),a0
        cmp.l a0,d1
        bhi fill
        rts
check:  move.l (a0),d0
        cmp.l a0,d0
        beq .same
        moveq #1,d7
.same:  lea 60(a0),a0
        cmp.l a0,d1
        bhi check
        rts

; a sector: its header, then 18 groups with sixteen bytes of parameters and 28 rows of samples
tone:   moveq #4,d0
.head:  move.w #0,(a1)+
        dbra d0,.head
        move.w #$0001,(a1)+             ; stereo, 37.8 kHz, 4 bits
        moveq #17,d0
.group: moveq #7,d1
.param: move.w #$0202,(a1)+
        dbra d1,.param
        moveq #27,d1
.high:  move.w #$2727,(a1)+             ; left of 28 samples, right of 56
        move.w #$2727,(a1)+
        subq.w #1,d1
        cmp.w #13,d1
        bne .high
.low:   move.w #$2929,(a1)+
        move.w #$2929,(a1)+
        dbra d1,.low
        dbra d0,.group
        rts

frame:  move.w TICKS,d6
.wait:  cmp.w TICKS,d6
        beq .wait
        rts

picture: tst.w CSR2                     ; takes the interrupt away
        addq.w #1,TICKS
        rte
timer:  addq.w #1,FIRED
        rte
disc:   tst.w CDIC+$3FF4
        bpl .sector
        addq.w #1,SOUNDS
.sector: tst.w CDIC+$3FF6
        bpl .none
        addq.w #1,SECTORS
        move.w CDIC+$3FFE,DBUF
        move.w #0,CDIC+$3FFE            ; one is enough
.none:  rte
pointer: move.b SLAVE+1,PACKET
        move.b SLAVE+1,PACKET+1
        move.b SLAVE+1,PACKET+2
        move.b SLAVE+1,PACKET+3
        rte
trap:   or.w #$2000,(sp)
        rte
berr:   move.w 6(sp),FRAME
        lea 58(sp),sp                   ; a 68010's frame has 29 words
        move.l BACK,a0
        jmp (a0)
fault:  move.w 6(sp),d0
        lea t_fault,a0
        bsr print
        bsr hex4
.stay:  bra .stay

; a string with 10 for a new line and 0 at its end
print:  move.b (a0)+,d0
        beq .done
        cmp.b #10,d0
        bne .letter
        bsr log
        move.l ROW,a1
        lea WIDE*8(a1),a1
        move.l a1,ROW
        move.l a1,PLACE
        bra print
.letter: bsr letter
        bra print
.done:  rts
hex4:   move.w d0,-(sp)
        lsr.w #8,d0
        bsr hex2
        move.w (sp)+,d0
hex2:   move.w d0,-(sp)
        lsr.w #4,d0
        bsr digit
        move.w (sp)+,d0
digit:  and.w #15,d0
        cmp.w #10,d0
        bcs .number
        addq.w #7,d0
.number: add.w #48,d0
letter: movem.l d0-d3/a0-a1,-(sp)
        bsr log
        and.w #$FF,d0
        sub.w #32,d0
        lsl.w #3,d0
        lea font,a0
        add.w d0,a0
        move.l PLACE,a1
        moveq #7,d1
.row:   move.b (a0)+,d0
        moveq #7,d2
.dot:   moveq #0,d3
        add.b d0,d0
        bcc .off
        moveq #1,d3
.off:   move.b d3,(a1)+
        dbra d2,.dot
        lea WIDE-8(a1),a1
        dbra d1,.row
        addq.l #8,PLACE
        movem.l (sp)+,d0-d3/a0-a1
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

t_title: db "VITRINE CD-I TEST",10,0
t_ram:  db 10,"RAM       ",0
t_nvram: db 10,"NVRAM     ",0
t_date: db 10,"DATE      ",0
t_user: db 10,"USER SR   ",0
t_berr: db 10,"BUS ERROR ",0
t_loops: db 10,"LOOPS     ",0
t_timer: db 10,"TIMER     ",0
t_lines: db 10,"LINES     ",0
t_disc: db 10,"DISC      ",0
t_none: db "NONE",0
t_sound: db 10,"SOUND     ",0
t_pointer: db 10,"POINTER   ",0
t_all:  db 10,"ALL SEEN",0
t_fault: db 10,"BAD EXCEPTION ",0
t_good: db "GOOD",0
t_bad:  db "BAD",0
        align 2
        include "../common/font.asm"
