; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own boot ROM for testing the Mega-CD, 8K. The console's processor writes the CD's program RAM through its
; window and starts the second processor there; that has a copy of this ROM, with vectors of its own. Then the two pass
; the word RAM to and fro, whole and by halves; time the timers and the interrupts; test the sound chip's RAM and the
; RAM with the battery; turn a picture by an eighth; and look for the disc of disc.asm and copy its text out of the
; decoder. The page ends in the console's RAM as well, as bytes.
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
WINDOW  equ $020000             ; the program RAM, by 128K
WORDS   equ $200000
CELLS   equ $220000
GA      equ $A12000             ; the gate array from the console's side
ASK     equ $A12010
ANSWER  equ $A12020
; and from the other one's
SGA     equ $FF8000
SASK    equ $FF8010
SANSWER equ $FF8020
SWORDS  equ $080000
SHALF   equ $0C0000
KEPT    equ $FE0001
PCM     equ $FF0001
PCMRAM  equ $FF2001
; in the program RAM
COUNT1  equ $6000               ; interrupts, by their levels
SEEN    equ $6020
HEADER  equ $6030               ; the decoder's registers 4 to 15
SEND    equ $6040               ; the next command to the drive
STATE   equ $6050               ; what it said last
FOUND   equ $6100
AGAIN   equ $7000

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
        db "SEGA MEGA DRIVE VITRINE'S TEST ROM FOR THE CD   "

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

; the line interrupt's vector is a register
        moveq #0,d7
        move.w #$1234,GA+6
        move.l $70,d0
        cmp.l #$FFFF1234,d0
        beq .vector
        moveq #1,d7
.vector: lea t_vector,a0
        bsr verdict

; ---- the program RAM, by its four windows ----
        move.w #$0002,GA        ; the bus
.bus:   btst #1,GA+1
        beq .bus
        moveq #0,d7
        moveq #0,d3
.bank:  move.w d3,d0
        lsl.w #6,d0
        move.b d0,GA+3
        lea WINDOW,a0
        move.w #$FFFF,d0
.pfill: move.w a0,d1
        add.w d3,d1
        move.w d1,(a0)+
        dbra d0,.pfill
        addq.w #1,d3
        cmp.w #4,d3
        bne .bank
        moveq #0,d3
.bank2: move.w d3,d0
        lsl.w #6,d0
        move.b d0,GA+3
        lea WINDOW,a0
        move.w #$FFFF,d0
.pread: move.w a0,d1
        add.w d3,d1
        cmp.w (a0)+,d1
        beq .psame
        moveq #1,d7
.psame: dbra d0,.pread
        addq.w #1,d3
        cmp.w #4,d3
        bne .bank2
        lea t_program,a0
        bsr verdict
; this ROM goes to its start, with the other processor's vectors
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
        clr.w ASK
        move.b #1,GA+1          ; and it runs
        moveq #1,d0
        bsr ask
        lea t_second,a0
        bsr print
        move.w ANSWER+2,d0
        bsr hex4

; ---- the word RAM ----
        lea WORDS,a0
        move.l #$1FFFF,d0
.wfill: move.w a0,(a0)+
        subq.l #1,d0
        bpl .wfill
        move.b #2,GA+3          ; to the other side
        moveq #2,d0
        bsr ask
        moveq #0,d7
        tst.w ANSWER+2          ; what it found
        beq .wback
        moveq #1,d7
.wback: btst #0,GA+3
        beq .wback
        lea WORDS,a0
        move.l #$1FFFF,d0
.wread: move.w a0,d1
        not.w d1
        cmp.w (a0)+,d1
        beq .wsame
        moveq #1,d7
.wsame: subq.l #1,d0
        bpl .wread
        lea t_words,a0
        bsr verdict
; by halves: this one's gets 1111, the other's 2222 and a line of dots, and they change places
        moveq #3,d0
        bsr ask
        moveq #0,d7
        move.w #$1111,WORDS
        move.w #$5678,WORDS+$100
        cmp.w #$5678,CELLS+4    ; the same line by the characters' window
        beq .cells
        moveq #1,d7
.cells: move.b #0,GA+3          ; asks for the other half
        moveq #4,d0
        bsr ask
        cmp.w #$1111,ANSWER+2
        beq .half1
        moveq #1,d7
.half1: cmp.w #$2222,WORDS
        beq .half2
        moveq #1,d7
.half2: cmp.w #$ABCD,WORDS+$40
        beq .dots
        moveq #1,d7
.dots:  moveq #5,d0
        bsr ask                 ; whole again
        lea t_halves,a0
        bsr verdict

; ---- times and interrupts ----
        moveq #6,d0
        bsr ask
        lea t_watch,a0
        bsr print
        move.w ANSWER+2,d0
        bsr hex4
        lea t_timer,a0
        bsr print
        move.w ANSWER+4,d0
        bsr hex4
        moveq #9,d3
.irq:   move.b #1,GA
        moveq #100,d0
.pause: dbra d0,.pause
        dbra d3,.irq
        moveq #7,d0
        bsr ask
        lea t_level2,a0
        bsr print
        move.w ANSWER+2,d0
        bsr hex4

; ---- the sound chip and the battery's RAM ----
        moveq #8,d0
        bsr ask
        move.w ANSWER+2,d7
        lea t_samples,a0
        bsr verdict
        move.w ANSWER+4,d7
        lea t_kept,a0
        bsr verdict

; ---- the turned picture ----
        move.b #2,GA+3
        moveq #9,d0
        bsr ask
        lea t_turned,a0
        bsr print
        move.w ANSWER+2,d0      ; how long it took
        bsr hex4
.pback: btst #0,GA+3
        beq .pback
        lea copy_words,a0
        bsr registers
        move.l #$60000080,CTRL  ; to 2000h
; each word that is copied comes one late: it begins a word later, and the first is put there by itself
.copying: move.w CTRL,d0
        btst #1,d0
        bne .copying
        move.l #$60000000,CTRL
        move.w WORDS+$10000,DATA
        moveq #0,d2             ; its characters go down each column
.down:  move.w d2,d0
        and.w #7,d0
        mulu #128,d0
        move.w d2,d1
        lsr.w #3,d1
        add.w d1,d1
        add.w d1,d0
        add.w #PLANE+$23A-$C000,d0
        and.l #$3FFF,d0
        swap d0
        or.l #$40000003,d0
        move.l d0,CTRL
        move.w d2,d0
        add.w #$100,d0
        move.w d0,DATA
        addq.w #1,d2
        cmp.w #64,d2
        bne .down

; ---- the disc ----
        moveq #10,d0
        bsr ask
        lea t_disc,a0
        bsr print
        move.w ANSWER+2,d0      ; the drive's state
        bsr hex2
        moveq #32,d0
        bsr letter
        move.w ANSWER+4,d0      ; first and last track
        bsr hex4
        moveq #32,d0
        bsr letter
        move.w ANSWER+6,d7
        tst.w d7
        bmi .page               ; no disc
        move.b #3,GA+1          ; the text is in the program RAM
.bus2:  btst #1,GA+1
        beq .bus2
        lea WINDOW+FOUND+8,a0
        lea LOG-$40,a1
        moveq #16,d0
.name:  move.b (a0)+,(a1)+
        dbra d0,.name
        clr.b (a1)
        move.b #1,GA+1
        lea t_name,a0
        bsr print
        lea LOG-$40,a0
        bsr print
        lea t_copies,a0
        bsr verdict
        lea t_subcode,a0
        bsr print
        move.w ANSWER+8,d0
        bsr hex4
.page:  lea t_done,a0
        bsr print

; the page as bytes
        move.w #$2700,sr
        move.l #$00000003,CTRL
        lea LOG,a0
        move.w #64*28-1,d0
.log:   move.w DATA,d1
        move.b d1,(a0)+
        dbra d0,.log
        move.w #$2000,sr
.on:    bra .on

; the other processor's answer to d0
ask:    move.l d1,-(sp)
        move.w d0,ASK
        move.l #$300000,d1
.wait:  subq.l #1,d1
        beq .never
        cmp.w ANSWER,d0
        bne .wait
        clr.w ASK
.over:  tst.w ANSWER
        bne .over
        move.l (sp)+,d1
        rts
.never: lea t_never,a0
        bsr print
.stop:  bra .stop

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
        dwbe 0,crash,0,crash,0,crash,0,level1,0,level2,0,level3,0,level4,0,level5,0,level6,0,crash

crash:  move.w #$DEAD,SANSWER+14
        bra crash

sub:    lea COUNT1,a0
        moveq #63,d0
.zero:  clr.l (a0)+
        dbra d0,.zero
        clr.w SANSWER
        move.b #$04,SGA+$33     ; the console's interrupt
        move.w #$2000,sr
.idle:  move.w SASK,d0
        beq .idle
        cmp.w SASK,d0
        bne .idle
        move.w d0,-(sp)
        add.w d0,d0
        lea jobs,a0
        adda.w d0,a0
        movea.w (a0),a0
        jsr (a0)
        move.w (sp)+,d0
        move.w d0,SANSWER
.taken: tst.w SASK
        bne .taken
        clr.w SANSWER
        bra .idle

jobs:   dwbe crash,job_hello,job_words,job_halves,job_change,job_whole,job_times,job_level2,job_memories,job_turn,job_disc

job_hello:
        move.w #$CD68,SANSWER+2
        rts

job_words:
        moveq #0,d7
        lea SWORDS,a0
        move.l #$1FFFF,d0
.word:  move.w a0,d1
        move.w (a0),d2
        cmp.w d1,d2
        beq .same
        moveq #1,d7
.same:  not.w d2
        move.w d2,(a0)+
        subq.l #1,d0
        bpl .word
        move.w d7,SANSWER+2
        move.b #1,SGA+3         ; back to the console
        rts

job_halves:
        move.b #4,SGA+3
        move.w #$2222,SHALF
        move.l #$0A0B0C0D,SWORDS+$80
        rts

job_change:
        btst #1,SGA+3
        beq job_change
        move.b #5,SGA+3
        move.w SHALF,SANSWER+2
        rts

job_whole:
        move.b #1,SGA+3
        rts

; a loop by the stopwatch, and the timer's interrupts in 2000 of its steps
job_times:
        move.w #0,SGA+$0C
        move.w #999,d0
.loop:  dbra d0,.loop
        move.w SGA+$0C,SANSWER+2
        move.b #$0C,SGA+$33
        move.b #99,SGA+$31
        move.w #0,SGA+$0C
.wait:  cmp.w #2010,SGA+$0C
        blt .wait
        move.b #0,SGA+$31
        move.b #$04,SGA+$33
        move.w COUNT1+6,SANSWER+4
        rts

job_level2:
        move.w COUNT1+4,SANSWER+2
        rts

; sixteen banks of the sound chip's RAM; then a wave in the first, on two channels
job_memories:
        moveq #0,d7
        moveq #15,d3
.bank:  move.w d3,d0
        move.b d0,PCM+$0E
        lea PCMRAM,a0
        move.w #$FFF,d0
.fill:  move.b d0,d1
        eor.b d3,d1
        move.b d1,(a0)
        addq.l #2,a0
        dbra d0,.fill
        dbra d3,.bank
        moveq #15,d3
.bank2: move.w d3,d0
        move.b d0,PCM+$0E
        lea PCMRAM,a0
        move.w #$FFF,d0
.read:  move.b d0,d1
        eor.b d3,d1
        cmp.b (a0),d1
        beq .same
        moveq #1,d7
.same:  addq.l #2,a0
        dbra d0,.read
        dbra d3,.bank2
        move.w d7,SANSWER+2
        move.b #0,PCM+$0E
        lea PCMRAM,a0
        moveq #63,d0
.wave:  move.b d0,d1            ; a slope, by sign and size
        lsl.b #2,d1
        and.b #$FE,d1
        move.b d1,(a0)
        addq.l #2,a0
        dbra d0,.wave
        move.b #$FF,(a0)        ; from here to the start again
        moveq #1,d3
.voice: move.b d3,d0
        or.b #$C0,d0
        move.b d0,PCM+$0E
        move.b #$60,PCM
        move.b #$F1,d0
        tst.w d3
        beq .left
        move.b #$1F,d0
.left:  move.b d0,PCM+2
        move.b #0,PCM+4
        move.w d3,d0
        addq.w #4,d0
        move.b d0,PCM+6
        move.b #0,PCM+8
        move.b #0,PCM+10
        move.b #0,PCM+12
        dbra d3,.voice
        move.b #$FC,PCM+$10
; the battery's RAM keeps what is in it
        moveq #0,d7
        lea KEPT,a0
        move.w #$1FFF,d0
.kept:  move.b (a0),d1
        move.b d0,(a0)
        cmp.b (a0),d0
        beq .right
        moveq #1,d7
.right: move.b d1,(a0)
        addq.l #2,a0
        dbra d0,.kept
        move.w d7,SANSWER+4
        rts

; stamps of 16 dots, each a frame with a corner; the map has them turned and mirrored in each way
job_turn:
        btst #1,SGA+3
        beq job_turn
        lea SWORDS,a0
        move.w #$7FFF,d0
.clear: clr.l (a0)+
        dbra d0,.clear
        lea SWORDS+$80,a0       ; the first stamp but one
        moveq #0,d2             ; down its left column, then the right
.stamp: moveq #0,d3
        move.w d2,d4
        and.w #15,d4
        moveq #7,d0
.dots:  lsl.l #4,d3
        moveq #2,d1
        tst.w d4
        beq .dot
        cmp.w #15,d4
        beq .dot
        moveq #5,d1
        cmp.w #6,d4
        blt .corner
        moveq #3,d1
.corner: cmp.w #16,d2
        blt .dot
        moveq #4,d1
.dot:   or.l d1,d3
        dbra d0,.dots
        move.l d3,(a0)+
        addq.w #1,d2
        cmp.w #32,d2
        bne .stamp
        lea SWORDS+$1000,a0     ; the map
        moveq #0,d2
        move.w #255,d0
.map:   move.w d2,d1
        and.w #7,d1
        ror.w #3,d1
        or.w #1,d1
        move.w d1,(a0)+
        addq.w #1,d2
        dbra d0,.map
        lea SWORDS+$2000,a0     ; 64 lines, each an eighth of a turn round
        move.w #$0400,d1        ; across, with three bits of parts
        move.w #$0100,d2
        moveq #63,d0
.vector: move.w d1,(a0)+
        move.w d2,(a0)+
        move.w #1448,(a0)+
        move.w #1448,(a0)+
        subq.w #6,d1
        addq.w #6,d2
        dbra d0,.vector
        move.b #$06,SGA+$33
        move.w #0,SGA+$0C
        move.w #1,SGA+$58       ; it repeats; stamps of 16, a map of 256
        move.w #$1000/4,SGA+$5A
        move.w #7,SGA+$5C       ; eight characters down
        move.w #$10000/4,SGA+$5E
        move.w #0,SGA+$60
        move.w #64,SGA+$62
        move.w #64,SGA+$64
        move.w #$2000/4,SGA+$66
.wait:  tst.w COUNT1+2
        beq .wait
        move.w SGA+$0C,SANSWER+2
        move.b #$04,SGA+$33
        move.b #1,SGA+3
        rts

; ---- the drive ----
job_disc:
        btst #0,SGA+1           ; its processor is ready
        beq job_disc
        lea idle,a0
        bsr order
        move.b #$54,SGA+$33
        move.b #4,SGA+$37
.table: bsr turn                ; until the contents are read
        move.b STATE,d0
        cmp.b #11,d0
        beq .none
        cmp.b #4,d0
        bne .table
        lea ask_tracks,a0
        bsr order
        bsr turn
        bsr turn
        bsr turn
        move.b STATE+2,d0       ; tens and ones of both
        lsl.w #4,d0
        or.b STATE+3,d0
        lsl.w #4,d0
        or.b STATE+4,d0
        lsl.w #4,d0
        or.b STATE+5,d0
        move.w d0,SANSWER+4
; the decoder, from the start of its buffer
        move.b #15,SGA+5
        move.b #0,SGA+7
        move.b #1,SGA+5
        move.b #$22,SGA+7
        move.b #12,SGA+5
        move.b #0,SGA+7
        move.b #0,SGA+7
        move.b #10,SGA+5
        move.b #$84,SGA+7
        move.b #$80,SGA+7
        move.b #$74,SGA+$33
        lea play,a0
        bsr order
        bsr turn
        lea idle,a0
        bsr order
.sector: tst.w SEEN
        beq .sector
        lea FOUND,a0            ; by the register, a word at a time
        move.b #3,SGA+4
        bsr transfer
        move.w #1023,d0
.word:  btst #6,SGA+4
        beq .word
        move.w SGA+8,(a0)+
        dbra d0,.word
        moveq #0,d7
        bsr ended
        move.b #5,SGA+4         ; and by itself, to the program RAM
        move.w #AGAIN/8,SGA+$0A
        bsr transfer
        bsr ended
        lea FOUND,a0
        lea AGAIN,a1
        move.w #511,d0
.check: move.l (a0)+,d1
        cmp.l (a1)+,d1
        beq .same
        moveq #1,d7
.same:  dbra d0,.check
        move.w d7,SANSWER+6
        move.w COUNT1+12,SANSWER+8
        bra .state
.none:  move.w #0,SANSWER+4
        move.w #$FFFF,SANSWER+6
.state: moveq #0,d0
        move.b STATE,d0
        move.w d0,SANSWER+2
        move.b #$04,SGA+$33
        rts

; 2048 bytes behind the sector's header
transfer:
        move.b #2,SGA+5
        move.b #$FF,SGA+7
        move.b #$07,SGA+7
        moveq #0,d0
        move.b HEADER+5,d0
        lsl.w #8,d0
        move.b HEADER+4,d0
        addq.w #4,d0
        move.b d0,SGA+7
        lsr.w #8,d0
        move.b d0,SGA+7
        move.b #0,SGA+7         ; register 6: go
        rts
; wait for its end, and take its interrupt away
ended:  btst #7,SGA+4
        beq ended
        move.b #7,SGA+5
        move.b #0,SGA+7
        rts

; the command for the next time, with its check
order:  move.w #$2700,sr
        lea SEND,a1
        moveq #0,d1
        moveq #8,d0
.each:  move.b (a0)+,d2
        add.b d2,d1
        move.b d2,(a1)+
        dbra d0,.each
        not.b d1
        and.b #15,d1
        move.b d1,(a1)
        move.w #$2000,sr
        rts
; the drive's next word
turn:   move.w COUNT1+8,d0
.wait:  cmp.w COUNT1+8,d0
        beq .wait
        rts

level1: addq.w #1,COUNT1+2
        rte
level2: addq.w #1,COUNT1+4
        rte
level3: addq.w #1,COUNT1+6
        rte
level4: movem.l d0/a0-a1,-(sp)
        lea SGA+$38,a0
        lea STATE,a1
        moveq #9,d0
.state: move.b (a0)+,(a1)+
        dbra d0,.state
        lea SEND,a1
        moveq #9,d0
.send:  move.b (a1)+,(a0)+
        dbra d0,.send
        addq.w #1,COUNT1+8
        movem.l (sp)+,d0/a0-a1
        rte
; a sector is in: if it is the seventeenth, where
level5: addq.w #1,COUNT1+10
        tst.w SEEN
        bne .old
        movem.l d0/a0,-(sp)
        lea HEADER,a0
        move.b #4,SGA+5
        moveq #11,d0
.read:  move.b SGA+7,(a0)+
        dbra d0,.read
        cmp.l #$00021601,HEADER
        bne .other
        addq.w #1,SEEN
.other: movem.l (sp)+,d0/a0
        rte
.old:   move.b #15,SGA+5
        tst.b SGA+7
        rte
level6: addq.w #1,COUNT1+12
        rte

idle:   db 0,0,0,0,0,0,0,0,0
ask_tracks: db 2,0,0,4,0,0,0,0,0
play:   db 3,0,0,0,0,2,1,6,0
        align 2

t_title: db 10,"VITRINE MEGA-CD TEST",0
t_vector: db 10,10,"LINE VECTOR    ",0
t_program: db 10,"PROGRAM RAM    ",0
t_second: db 10,"SECOND 68000   ",0
t_words: db 10,"WORD RAM       ",0
t_halves: db 10,"ITS HALVES     ",0
t_watch: db 10,"STOPWATCH      ",0
t_timer: db 10,"TIMER          ",0
t_level2: db 10,"LEVEL 2        ",0
t_samples: db 10,"SAMPLE RAM     ",0
t_kept: db 10,"BACKUP RAM     ",0
t_turned: db 10,"TURNED IN      ",0
t_disc: db 10,"DISC           ",0
t_name: db 10,"               ",0
t_copies: db 10,"ITS COPIES     ",0
t_subcode: db 10,"SUBCODE        ",0
t_done: db 10,10,"ALL SEEN",0
t_never: db 10,10,"NO ANSWER",0
t_good: db "GOOD",0
t_bad:  db "BAD",0
        align 2

text_mode:
        dwbe $8004,$8174,$8230,$8300,$8407,$8554,$8700,$8AFF,$8B00,$8C81,$8D2B,$8F02,$9001,$9100,$9200,0
; 2048 bytes from 210000h, one word on
copy_words:
        dwbe $8F02,$9300,$9404
        dwbe $9501,$9680,$9710,0
colours:
        dwbe $000,$EEE,$00E,$0E0,$E00,$0EE,$EE0,$E0E,$888,$444,$26A,$A62,$6A2,$2A6,$A26,$62A
font:   font 8
