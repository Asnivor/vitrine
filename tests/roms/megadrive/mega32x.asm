; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test cartridge for the 32X, 64K. The 68000 switches the 32X on, waits for both SH-2s, and sends them one
; task after the other: the memory, the times of reads and writes, sums, the divider, the interrupts of the picture and
; of the pulses, words through the queue by DMA, the 68000's interrupt to the second one, and a count that both add to,
; each only while it has the lock. At the end the first one draws a picture in the three ways that there are, under and over the console's text, and plays a tone.
;
; The file is assembled for $880000, where the 68000 sees it once the 32X is on.
        cpu 68000
BASE    equ $880000
DATA    equ $C00000
CTRL    equ $C00004
TONES   equ $C00011
VARS    equ $FF8000
TICKS   equ VARS
PLACE   equ VARS+4
LOG     equ $FF9000
STACK   equ $FFFF00
PLANE   equ $C000
MARS    equ $A15100
QUEUE   equ $A15112
COMM    equ $A15120

        org BASE
        dwbe STACK>>16,STACK&$FFFF
        dwbe 0,start-BASE
        org BASE+$100
        db "SEGA 32X        "
        db "(C)VITR 2026.DEC"
        db "VITRINE 32X TEST CARTRIDGE                      "
        db "VITRINE 32X TEST CARTRIDGE                      "
        db "GM 00000000-00"
        dwbe 0
        db "J               "
        dwbe 0,0,0,$FFFF,$FF,0,$FF,$FFFF
        org BASE+$1F0
        db "JUE             "
; the exceptions, once the 32X is on
        org BASE+$200
        jmp running
        jmp fault
        jmp fault
        jmp fault
        jmp fault
        jmp fault
        jmp fault
        jmp fault
        jmp fault
        jmp fault
        jmp fault
        jmp fault
        jmp fault
        jmp fault
        jmp fault
        jmp fault
        jmp fault
        jmp fault
        jmp fault
        jmp fault
        jmp fault
        jmp fault
        jmp fault
        jmp none
        jmp none
        jmp none
        jmp none
        jmp none
        jmp none
        jmp blank
        jmp none
        org BASE+$3C0
        db "MARS CHECK MODE "
        dwbe 0,0
        dwbe 0,shcode-BASE      ; from here
        dwbe 0,0                ; to the memory's start
        dwbe 0,shend-shcode
        dwbe $0600,first-shcode
        dwbe $0600,second-shcode
        dwbe $0600,0            ; both have the same vectors
        dwbe $0600,0

start:  move.w #$2700,sr
        move.b $A10001,d0
        and.b #$0F,d0
        beq .open
        move.l #$53454741,$A14000
.open:  lea running,a0
        lea MARS,a1
        move.w #$0083,d0        ; on, and the SH-2s run
        move.w d0,(a1)
        jmp (a0)                ; the last word that is read at the old place

running: move.w #$2700,sr
        lea STACK,sp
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

; both have started
        lea t_first,a0
        bsr print
        lea COMM,a0
        move.l #$4D5F4F4B,d0
        bsr expect
        lea t_second,a0
        bsr print
        lea COMM+4,a0
        move.l #$535F4F4B,d0
        bsr expect
        move.l #0,COMM
        move.l #0,COMM+4

; the 32X's marks, and which of the vectors can be written
        lea t_marks,a0
        bsr print
        move.w $A130EC,d0
        bsr hex4
        move.w $A130EE,d0
        bsr hex4
        lea t_vector,a0
        bsr print
        move.w #$1234,$000070
        move.w #$5678,$000074
        move.w $000070,d0
        bsr hex4
        move.w $000074,d0
        bsr hex4

; the tasks that need no help
        moveq #1,d3
        lea names,a2
.task:  movea.l (a2)+,a0
        bsr print
        move.w d3,COMM
        bsr done
        lea COMM+2,a3
        move.w (a2)+,d2         ; how many answers less one
.word:  move.w (a3)+,d0
        bsr hex4
        move.w #32,d0
        bsr letter
        dbra d2,.word
        addq.w #1,d3
        cmp.w #6,d3
        bne .task

; 64 words through the queue
        lea t_queue,a0
        bsr print
        move.w #64,MARS+16
        move.b #4,MARS+7
        move.w #6,COMM
.ready: move.w COMM+2,d0
        cmp.w #$6000,d0
        bne .ready
        move.w #63,d1
        move.w #$101,d0
.push:  btst #7,MARS+7
        bne .push
        move.w d0,QUEUE
        add.w #$101,d0
        dbra d1,.push
        bsr done
        move.w COMM+2,d0
        bsr hex4
        move.w #32,d0
        bsr letter
        move.b MARS+7,d0        ; and it has switched itself off
        bsr hex2

; the interrupt to the second one, three times
        lea t_call,a0
        bsr print
        moveq #2,d1
.call:  move.b #2,MARS+3
.taken: btst #1,MARS+3
        bne .taken
        dbra d1,.call
        bsr frame
        move.w COMM+14,d0
        bsr hex4

; both add to one number, 2000 times each
        lea t_lock,a0
        bsr print
        move.w #8,COMM
        move.b #2,MARS+3
        bsr done
        move.w COMM+2,d0
        bsr hex4

        lea t_done,a0
        bsr print
        move.w #7,COMM          ; the picture
        bra page

; until the first one is ready for the next
done:   move.w COMM,d0
        bne done
        rts

frame:  move.w TICKS,d0
.same:  cmp.w TICKS,d0
        beq .same
        rts

; four letters at a0, as in d0
expect: move.w #$300,d1
.look:  cmp.l (a0),d0
        beq .good
        bsr short_wait
        dbra d1,.look
        lea t_bad,a0
        bra print
.good:  lea t_good,a0
        bra print
short_wait: move.w #500,d2
.on:    dbra d2,.on
        rts

page:   move.w #$2700,sr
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

names:  dwbe t_memory>>16,t_memory&$FFFF,0
        dwbe t_times>>16,t_times&$FFFF,4
        dwbe t_sums>>16,t_sums&$FFFF,2
        dwbe t_divide>>16,t_divide&$FFFF,2
        dwbe t_asks>>16,t_asks&$FFFF,2
t_title: db 10,"VITRINE 32X TEST",10,0
t_first: db 10,"THE FIRST SH2  ",0
t_second: db 10,"THE SECOND     ",0
t_marks: db 10,"THE MARK       ",0
t_vector: db 10,"ONE VECTOR     ",0
t_memory: db 10,"256K, FAULTS   ",0
t_times: db 10,"TIMES ",0
t_sums: db 10,"SUMS           ",0
t_divide: db 10,"THE DIVIDER    ",0
t_asks: db 10,"BLANKS, LINES  ",0
t_queue: db 10,"64 WORDS       ",0
t_call: db 10,"CALLED         ",0
t_lock: db 10,"BY TURNS       ",0
t_done: db 10,10,10,10,"ALL SEEN, BEFORE AND BEHIND",0
t_good: db "GOOD",0
t_bad:  db "BAD",0
        align 2

text_mode:
        dwbe $8004,$8174,$8230,$8300,$8407,$8554,$8700,$8AFF,$8B00,$8C81,$8D2B,$8F02,$9001,$9100,$9200,0
colours:
        dwbe $000,$EEE,$00E,$0E0,$E00,$0EE,$EE0,$E0E,$888,$444,$26A,$A62,$6A2,$2A6,$A26,$62A
font:   font 8

; ==== the SH-2s' program, which the first one's boot ROM copies to $06000000 ====
        cpu sh2
        org BASE+$8000
MEM     equ $06000000-$888000   ; from a label here to its place in the memory
OPEN    equ $26000000-$888000   ; and past the cache
shcode:
        long first+MEM,$06040000,first+MEM,$06040000
        long stuck+MEM,stuck+MEM,stuck+MEM,stuck+MEM,stuck+MEM,stuck+MEM,stuck+MEM,stuck+MEM
        long 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0
        long stuck+MEM,stuck+MEM,stuck+MEM,pulse+MEM,called+MEM,line+MEM,vblank+MEM,pressed+MEM

stuck:  bra stuck
        nop

; r14: the 32X's registers, r8: those from $20 on, r13: the counters, past the cache
first:  mov.l @(regs,pc),r14
        mov r14,r8
        add #32,r8
        mov.l @(counts,pc),r13
        mov.l @(top,pc),sp
.wait:  mov.w @(0,r8),r0
        tst r0,r0
        bf .wait
next:   mov.l @(regs,pc),r14
.look:  mov.w @(0,r8),r0
        tst r0,r0
        bt .look
        mov.l @(tasks,pc),r1
        shll2 r0
        mov.l @(r0,r1),r1
        jsr @r1
        nop
        mov #0,r0
        mov.l @(regs,pc),r14
        bra next
        mov.w r0,@(0,r8)
        align 4
regs:   long $20004000
counts: long counters+OPEN
top:    long $06040000
tasks:  long table+MEM
table:  long 0,memory+MEM,times+MEM,sums+MEM,divide+MEM,asks+MEM,through+MEM,picture+MEM,turns+MEM
counters: long 0,0,0,0,0,0,0,0

; ---- 1: the memory from $4000 on ----
memory: mov.l @(low,pc),r1
        mov.l @(high,pc),r2
        mov r1,r3
.fill:  mov.l r3,@r3
        add #4,r3
        cmp/eq r2,r3
        bf .fill
        mov r1,r3
        mov #0,r4
.check: mov.l @r3,r0
        cmp/eq r0,r3
        bt .same
        add #1,r4
.same:  add #4,r3
        cmp/eq r2,r3
        bf .check
        mov r4,r0
        rts
        mov.w r0,@(2,r8)
        align 4
low:    long $26004000
high:   long $2603F000

; ---- 2: the time of 256 reads each from the memory, the cartridge and the cache, and of writes to the picture ----
; Each is by the free-running timer, whose step is eight clocks.
times:  sts.l pr,@-sp
        mov.l @(cache,pc),r1
        mov #$11,r0
        mov.b r0,@r1
        mov.l @(mine,pc),r0
        mov.b r0,@r14           ; the picture is the SH-2s'
        mov.l @(loose,pc),r4
        bsr reads
        nop
        bsr reads
        nop
        mov.w r0,@(2,r8)
        mov.l @(rom,pc),r4
        bsr reads
        nop
        mov.w r0,@(4,r8)
        mov.l @(kept,pc),r4
        bsr reads
        nop
        bsr reads
        nop
        mov.w r0,@(6,r8)
        mov.l @(frames,pc),r4
        bsr writes
        nop
        bsr writes
        nop
        mov.w r0,@(8,r8)
        mov.l @(loose,pc),r4
        bsr writes
        nop
        mov.w r0,@(10,r8)
        lds.l @sp+,pr
        rts
        nop
reads:  sts.l pr,@-sp
        bsr clock
        mov #0,r5
        mov r0,r7
        mov.w @(count,pc),r6
        mov r4,r5
.more:  mov.l @r5,r1
        dt r6
        bf .more
        bsr clock
        nop
        sub r7,r0
        lds.l @sp+,pr
        rts
        extu.w r0,r0
writes: sts.l pr,@-sp
        bsr clock
        nop
        mov r0,r7
        mov.w @(count,pc),r6
        mov r4,r5
.more:  mov.w r6,@r5
        dt r6
        bf .more
        bsr clock
        nop
        sub r7,r0
        lds.l @sp+,pr
        rts
        extu.w r0,r0
clock:  mov.l @(timer,pc),r1
        mov.b @(2,r1),r0
        extu.b r0,r2
        mov.b @(3,r1),r0
        extu.b r0,r0
        shll8 r2
        rts
        or r2,r0
count:  dwbe 256
        align 4
cache:  long $FFFFFE92
mine:   long $80
loose:  long $26008000
rom:    long $22000000
kept:   long $06008000
frames: long $24010000
timer:  long $FFFFFE10

; ---- 3: sums ----
sums:   mov.l @(many,pc),r1     ; a division bit by bit
        mov #7,r0
        shll16 r0
        div0u                   ; the quotient's bits come out of T, so nothing else may change it
        div1 r0,r1
        div1 r0,r1
        div1 r0,r1
        div1 r0,r1
        div1 r0,r1
        div1 r0,r1
        div1 r0,r1
        div1 r0,r1
        div1 r0,r1
        div1 r0,r1
        div1 r0,r1
        div1 r0,r1
        div1 r0,r1
        div1 r0,r1
        div1 r0,r1
        div1 r0,r1
        rotcl r1
        extu.w r1,r0
        mov.w r0,@(2,r8)
        clrmac                  ; a row of products, then more than 48 bits hold
        mova @(row,pc),r0
        mov r0,r1
        mov r0,r2
        add #8,r2
        mac.w @r1+,@r2+
        mac.w @r1+,@r2+
        mac.w @r1+,@r2+
        mac.w @r1+,@r2+
        sts macl,r0
        mov.w r0,@(4,r8)
        sett
        stc sr,r3
        mov r3,r0
        or #2,r0
        ldc r0,sr
        mova @(big,pc),r0
        mov r0,r1
        mov r0,r2
        add #4,r2
        mac.l @r1+,@r2+
        ldc r3,sr
        sts mach,r0
        mov.w r0,@(6,r8)
        rts
        nop
        align 4
many:   long 100000
row:    dwbe 1000,2000,-3000,4000,5,-6,7,8
big:    long $7FFFFFFF,$7FFFFFFF

; ---- 4: the divider ----
divide: mov.l @(unit,pc),r3
        mov #-7,r1
        mov.l r1,@(0,r3)
        mov.l @(many2,pc),r1
        mov.l r1,@(4,r3)
        mov.l @(20,r3),r0
        mov.w r0,@(2,r8)
        mov.l @(16,r3),r0
        mov.w r0,@(4,r8)
        mov #0,r1
        mov.l r1,@(0,r3)
        mov.l r1,@(4,r3)
        mov.l @(8,r3),r0
        mov.w r0,@(6,r8)
        mov #0,r1
        rts
        mov.l r1,@(8,r3)
        align 4
unit:   long $FFFFFF00
many2:  long 1000

; ---- 5: in ten pictures: lines that asked, pulses that asked ----
asks:   sts.l pr,@-sp
        mov.l @(counts2,pc),r13
        mov.w @(period,pc),r0
        mov.w r0,@(18,r8)      ; 1046 clocks each
        mov.w @(both,pc),r0
        mov.w r0,@(16,r8)
        mov #0,r0
        mov.w r0,@(4,r14)       ; each line
        mov #$0D,r0
        mov.b r0,@(1,r14)
        mov #0,r1
        ldc r1,sr
        mov.l @r13,r2
.first: mov.l @r13,r3           ; from a blank on
        cmp/eq r2,r3
        bt .first
        mov #0,r1
        mov.l r1,@(4,r13)
        mov.l r1,@(8,r13)
        mov r3,r2
        add #10,r2
.ten:   mov.l @r13,r3
        cmp/eq r2,r3
        bf .ten
        mov.l @(4,r13),r4
        mov.l @(8,r13),r5
        mov #0,r0
        mov.b r0,@(1,r14)
        mov.w r0,@(16,r8)
        mov.w @(shut,pc),r1
        ldc r1,sr
        mov #10,r0
        mov.w r0,@(2,r8)
        mov r4,r0
        mov.w r0,@(4,r8)
        mov r5,r0
        mov.w r0,@(6,r8)
        lds.l @sp+,pr
        rts
        nop
period: dwbe 1047
both:   dwbe $0105
shut:   dwbe $00F0
        align 4
counts2: long counters+OPEN

; ---- 6: from the queue by DMA ----
through: mov.l @(dma,pc),r3
        mov.l @(port,pc),r1
        mov.l r1,@(0,r3)
        mov.l @(place,pc),r5
        mov.l r5,@(4,r3)
        mov #64,r1
        mov.l r1,@(8,r3)
        mov #0,r0
        mov.l @(choice,pc),r2
        mov.b r0,@r2
        mov.l @(12,r3),r0
        mov.w @(how,pc),r1
        mov.l r1,@(12,r3)
        mov #1,r1
        mov.l r1,@(48,r3)
        mov.w @(ready,pc),r0
        mov.w r0,@(2,r8)
.wait:  mov.l @(12,r3),r0
        tst #2,r0
        bt .wait
        mov #0,r1
        mov.l r1,@(12,r3)
        mov #64,r2
        mov #0,r0
.sum:   mov.w @r5+,r1
        add r1,r0
        dt r2
        bf .sum
        rts
        mov.w r0,@(2,r8)
how:    dwbe $4401
ready:  dwbe $6000
        align 4
dma:    long $FFFFFF80
port:   long $20004012
place:  long $26010000
choice: long $FFFFFE71

; ---- 7: the picture and a tone ----
; Both buffers get the same: at 0 where each line begins, at $200 black by palette, at $400 the palette in stripes, at
; $600 colours, at $900 runs.
picture: sts.l pr,@-sp
        mov.l @(video,pc),r12
        mov #$80-256,r0
        mov.b r0,@r14
        mov.l @(colours32,pc),r1
        mov #0,r2
        mov.w @(all,pc),r3
.shade: mov r2,r0               ; red up, blue down; over the text from 128 on
        shlr2 r0
        shlr r0
        mov #31,r4
        sub r0,r4
        shll8 r4
        shll2 r4
        or r4,r0
        mov r2,r4
        shlr2 r4
        shlr2 r4
        shlr2 r4
        shlr r4
        shll8 r4
        shll2 r4
        shll2 r4
        shll2 r4
        shll r4
        or r4,r0
        mov.w r0,@r1
        add #2,r1
        add #1,r2
        dt r3
        bf .shade
        mov.l @(colours32,pc),r1
        mov #0,r0
        mov.w r0,@r1
        bsr draw
        nop
        mov #1,r0               ; the other one, from the next blank on
        mov.b r0,@(11,r12)
.turn:  mov.b @(11,r12),r0
        tst #1,r0
        bt .turn
        bsr draw
        nop
        mov.l @(counts3,pc),r13
        mov #1,r0
        mov.b r0,@(1,r12)       ; by palette
        mov.w @(period2,pc),r0
        mov.w r0,@(18,r8)
        mov.w @(both2,pc),r0
        mov.w r0,@(16,r8)
        mov #0,r0
        mov.w r0,@(4,r14)
        mov #$0D,r0
        mov.b r0,@(1,r14)
        mov #0,r1
        ldc r1,sr
        lds.l @sp+,pr
        rts
        nop
all:    dwbe 256
period2: dwbe 1047
both2:  dwbe $0105
        align 4
video:  long $20004100
colours32: long $20004200
counts3: long counters+OPEN

draw:   mov.l @(buffer,pc),r1
        mov.w @(clear,pc),r3    ; from $200 to $400
        mov #0,r0
        mov.l @(empty,pc),r2
.black: mov.w r0,@r2
        add #2,r2
        dt r3
        bf .black
        mov.w @(plain,pc),r0    ; 144 lines of black
        mov.w @(l144,pc),r3
.one:   mov.w r0,@r1
        add #2,r1
        dt r3
        bf .one
        mov.w @(striped,pc),r0  ; 24 with stripes, each two dots further
        mov #24,r3
.two:   mov.w r0,@r1
        add #2,r1
        add #1,r0
        dt r3
        bf .two
        mov.w @(direct,pc),r0
        mov #28,r3
.three: mov.w r0,@r1
        add #2,r1
        dt r3
        bf .three
        mov.w @(runs,pc),r0
        mov #60,r3
.four:  mov.w r0,@r1
        add #2,r1
        dt r3
        bf .four
        mov.l @(stripes,pc),r1  ; 400 dots, one to a colour
        mov.w @(l200,pc),r3
        mov #0,r2
.dots:  mov r2,r0
        extu.b r0,r0
        shll8 r0
        mov r2,r4
        add #1,r4
        extu.b r4,r4
        or r4,r0
        mov.w r0,@r1
        add #2,r1
        add #2,r2
        dt r3
        bf .dots
        mov.l @(straight,pc),r1 ; 320 colours, green up
        mov.w @(l320,pc),r3
        mov #0,r2
.green: mov r2,r0
        shlr2 r0
        shlr r0
        shll2 r0
        shll2 r0
        shll r0
        mov.w r0,@r1
        add #2,r1
        add #1,r2
        dt r3
        bf .green
        mov.l @(lengths,pc),r1  ; 32 runs of ten dots
        mov #32,r3
        mov #0,r2
        mov.w @(ten,pc),r4
.run:   mov r2,r0
        or r4,r0
        mov.w r0,@r1
        add #2,r1
        add #4,r2
        dt r3
        bf .run
        rts
        nop
clear:  dwbe $200
plain:  dwbe $200
l144:   dwbe 144
striped: dwbe $400
direct: dwbe $600
runs:   dwbe $900
l200:   dwbe 200
l320:   dwbe 320
ten:    dwbe $0900
        align 4
buffer: long $24000000
empty:  long $24000400
stripes: long $24000800
straight: long $24000C00
lengths: long $24001200

; ---- interrupts ----
; the counters: blanks, lines, pulses, the line in the picture, and the tone's step
vblank: mov.l r0,@-sp
        mov.l r1,@-sp
        mov.l r2,@-sp
        mov.l @(regs3,pc),r2
        mov #0,r0
        mov.w r0,@(22,r2)
        mov.l @(counts4,pc),r1
        mov.l r0,@(12,r1)
        mov.l @r1,r0
        add #1,r0
        mov.l r0,@r1
        mov #1,r0
        mov.l @(video2,pc),r1
        mov.b r0,@(1,r1)
back:   mov.w @r2,r0            ; so that the clearing has arrived
        mov.l @sp+,r2
        mov.l @sp+,r1
        mov.l @sp+,r0
        rte
        nop

line:   mov.l r0,@-sp
        mov.l r1,@-sp
        mov.l r2,@-sp
        mov.l @(regs3,pc),r2
        mov.w r0,@(24,r2)
        mov.l @(counts4,pc),r1
        mov.l @(4,r1),r0
        add #1,r0
        mov.l r0,@(4,r1)
        mov.l @(12,r1),r0
        add #1,r0
        mov.l r0,@(12,r1)
        mov.w @(third,pc),r1
        cmp/ge r1,r0
        bt/s .set
        mov #3,r1
        mov.w @(second_part,pc),r1
        cmp/ge r1,r0
        bf back
        mov #2,r1
.set:   mov r1,r0
        mov.l @(video2,pc),r1
        bra back
        mov.b r0,@(1,r1)
third:  dwbe 196
second_part: dwbe 168

pulse:  mov.l r0,@-sp
        mov.l r1,@-sp
        mov.l r2,@-sp
        mov.l @(regs3,pc),r2
        mov.w r0,@(28,r2)
        mov.l @(counts4,pc),r1
        mov.l @(8,r1),r0
        add #1,r0
        mov.l r0,@(8,r1)
        mov.l @(16,r1),r0
        add #1,r0
        and #63,r0
        mov.l r0,@(16,r1)
        tst #32,r0
        mov.w @(less,pc),r0
        bt .low
        mov.w @(more,pc),r0
.low:   bra back
        mov.w r0,@(24,r8)
less:   dwbe 400
more:   dwbe 646

called: mov.l r0,@-sp
        mov.l r1,@-sp
        mov.l r2,@-sp
        mov.l @(regs3,pc),r2
        mov.w @(14,r8),r0
        add #1,r0
        mov.w r0,@(14,r8)
        cmp/eq #4,r0
        movt r7                 ; the second one looks at it
        bra back
        mov.w r0,@(26,r2)

pressed: mov.l r0,@-sp
        mov.l r1,@-sp
        mov.l r2,@-sp
        mov.l @(regs3,pc),r2
        bra back
        mov.w r0,@(20,r2)
        align 4
regs3:  long $20004000
counts4: long counters+OPEN
video2: long $20004100

; ---- 8: the first one's part of the count, which it says when the other has finished too ----
turns:  sts.l pr,@-sp
        bsr add_up
        nop
.wait:  mov.l @(8,r1),r0
        tst r0,r0
        bt .wait
        mov.l @(4,r1),r0
        mov.w r0,@(2,r8)
        lds.l @sp+,pr
        rts
        nop

; 2000 times: take the lock, add one, give it back
add_up: mov.l @(lock2,pc),r1
        mov.w @(rounds,pc),r2
.again: tas.b @r1
        bf .again
        mov.l @(4,r1),r0
        add #1,r0
        mov.l r0,@(4,r1)
        mov #0,r0
        mov.b r0,@r1
        dt r2
        bf .again
        rts
        nop
rounds: dwbe 2000
        align 4
lock2:  long lock+OPEN
lock:   long 0,0,0              ; the lock, the number, whether the second one has finished

; ==== the second one: it only waits to be called, and the fourth time it counts ====
second: mov.l @(regs4,pc),r14
        mov r14,r8
        add #32,r8
        mov.l @(top2,pc),sp
.wait:  mov.w @(4,r8),r0
        tst r0,r0
        bf .wait
        mov #0,r0
        mov.w r0,@(14,r8)
        mov #2,r0
        mov.b r0,@(1,r14)
        mov #0,r1
        ldc r1,sr
        mov #0,r7
.on:    tst r7,r7
        bt .on
        bsr add_up
        nop
        mov #1,r0
        mov.l r0,@(8,r1)        ; it has finished
.end:   bra .end
        nop
        align 4
regs4:  long $20004000
top2:   long $0603F800
shend:
