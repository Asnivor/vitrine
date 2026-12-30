; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our own ROM for the Sinclair QL. It tests the board's 128K and the expansion's memory, shows both of the ZX8301's modes
; and both screens, reads the clock, sends on the serial port, times a loop by the frames' interrupt, has the 8049 (whose
; program is ours too, ipc8049.asm) raise an interrupt, sound notes and read the keys, and asks a Trump Card about itself.
; On a CST Thor it tries that board's chips, and shows its keyboard's codes instead of the 8049's.
; The words are in ASCII from $30000 on, 64 to a row.
        cpu 68000
CLOCK   equ $18000              ; read: the seconds; written: cleared, stepped
SENDING equ $18002              ; the speed and the port
LINK    equ $18003
STATUS  equ $18020
PENDING equ $18021
DATA    equ $18022
DISPLAY equ $18063
CARD    equ $10000              ; the Trump Card's ROM, and its WD1772
DISK    equ $1C000
THOR    equ $E0000              ; the Thor's ROM, and its board's chips
SCSI    equ $FFF00
WD      equ $FFF10
PORTA   equ $FFF40              ; the 6821: drives and mouse, then the printer
CONTA   equ $FFF44
PORTB   equ $FFF48
CONTB   equ $FFF4C
STROBE  equ $FFF6C
SERIAL  equ $FFF50              ; the 6850: status, then data
TIMEVAL equ $FFF80              ; the clock chip: data, then address
TIMEREG equ $FFFC0
SCREEN  equ $20000
SECOND  equ $28000
WORDS   equ $30000
COLUMNS equ 64
VARS    equ $30800
CURSOR  equ VARS
FRAMES  equ VARS+4
CALLS   equ VARS+6
STACK   equ $3FF00

        org 0
        dwbe STACK>>16,STACK&$FFFF,0,start
        ds $68-$,0
        dwbe 0,frame            ; level 2
        ds $74-$,0
        dwbe 0,called           ; level 5
        ds $100-$,0

start:  move.w #$2700,sr
        move.b #0,DISPLAY
        move.b #$1F,PENDING
        moveq #0,d7
        lea $20000,a0
        lea $40000,a1
        moveq #4,d4
        lea .tested,a6
        bra ramtest
.tested: lea STACK,sp
        move.w d7,-(sp)
        moveq #0,d7
        lea WORDS,a0
        move.w #511,d0
.clear: move.l #$20202020,(a0)+
        dbra d0,.clear
        clr.l FRAMES

        lea t_title,a0
        moveq #0,d0
        bsr line
        lea t_ram,a0
        moveq #2,d0
        bsr line
        move.w (sp)+,d7
        bsr verdict

; the expansion's memory, by 64K; the last such that keeps a word of its own is the end
        lea t_more,a0
        bsr print
        lea $40000,a0
.size:  move.l #$5AA55AA5,(a0)
        cmp.l #$5AA55AA5,(a0)
        bne .sized
        clr.l $20000
        tst.l (a0)              ; not the board's again
        beq .sized
        adda.l #$10000,a0
        cmpa.l #$100000,a0
        bne .size
.sized: move.l a0,d5
        cmpa.l #$40000,a0
        beq .none
        movea.l d5,a1
        lea $40000,a0
        move.l #1028,d4
        lea .more,a6
        bra ramtest
.more:  move.l d5,d0
        bsr hex8
        bsr space
        bsr verdict
        bra .clock
.none:  lea t_none,a0
        bsr print

.clock: move.b #0,CLOCK
        move.b #0,CLOCK+1       ; a step for each of its four bytes
        lea t_clock,a0
        moveq #3,d0
        bsr line
        move.l CLOCK,d0
        bsr hex8

        lea t_loops,a0
        bsr print
        move.w #$2000,sr
        moveq #1,d0
        bsr wait
        move.w FRAMES,d1
        moveq #0,d0
.count: addq.l #1,d0
        cmp.w FRAMES,d1
        beq .count
        bsr hex4

; 32 bytes at 9600 baud
        lea t_serial,a0
        moveq #4,d0
        bsr line
        move.b #1,SENDING
        move.w FRAMES,d5
        moveq #31,d1
.send:  btst #1,STATUS
        bne .send
        move.b d1,DATA
        dbra d1,.send
        move.w FRAMES,d0
        sub.w d5,d0
        bsr hex2
        lea t_frames,a0
        bsr print
        move.b STATUS,d0
        bsr hex2

; the 8049's program answers its first byte with this
        lea t_ipc,a0
        moveq #5,d0
        bsr line
        moveq #$20,d0
        bsr ipc
        cmp.b #$A5,d0
        beq .answered
        addq.w #1,d7
.answered: moveq #$41,d0         ; an interrupt, please
        bsr ipc
        moveq #$20,d0
        bsr ipc
        tst.w CALLS
        bne .called
        addq.w #1,d7
.called: bsr verdict

; the card's ROM begins as one, and its WD1772 keeps what it is told
        lea t_card,a0
        moveq #6,d0
        bsr line
        cmp.l #$4AFB0001,CARD
        beq .card
        lea t_none,a0
        bsr print
        bra .modes
.card:  move.b #$5A,DISK+1
        move.b #$C3,DISK+2
        moveq #100,d0
.settle: dbra d0,.settle
        cmp.b #$5A,DISK+1
        beq .track
        addq.w #1,d7
.track: cmp.b #$C3,DISK+2
        beq .sector
        addq.w #1,d7
.sector: bsr verdict
        bsr space
        move.b DISK,d0
        bsr hex2
        lea CARD+4,a0
        bsr print

; the lower part of the screen: every byte in both modes, and the second screen with its colours the other way
.modes: cmp.l #$4AFB0001,THOR
        bne .plain
        bsr board
.plain: lea SCREEN+140*128,a0
        moveq #0,d0
.bars:  move.w d0,(a0)+
        add.w #$0101,d0
        cmpa.l #SCREEN+$7800,a0
        bne .bars
        lea SCREEN,a0
        lea SECOND,a1
.copy:  move.l (a0)+,d0
        not.l d0
        move.l d0,(a1)+
        cmpa.l #SCREEN+$8000,a0
        bne .copy
        lea choices,a0
.mode:  move.b (a0)+,d0
        move.b d0,DISPLAY
        moveq #30,d0
        bsr wait
        cmpa.l #choices+5,a0
        bne .mode
        lea t_sound,a0
        moveq #7,d0
        bsr line
        move.b #$80+20,d0
.note:  move.b d0,d5
        bsr ipc
        moveq #$20,d0
        bsr ipc
        move.b d5,d0
        add.b #20,d0
        bmi .note
        lea t_done,a0
        bsr print
        lea t_ready,a0
        moveq #9,d0
        bsr line

; each answer is to the byte before
keys:   lea t_keys,a0
        moveq #10,d0
        bsr line
        cmp.l #$4AFB0001,THOR
        bne .matrix
        moveq #18,d5
.code:  btst #0,SERIAL
        beq .code
        move.b SERIAL+8,d0
        bsr hex2
        dbra d5,.code
        bra keys
.matrix: moveq #0,d0
        bsr ipc
        moveq #1,d5
.column: move.b d5,d0
        bsr ipc
        bsr hex2
        addq.b #1,d5
        cmp.b #9,d5
        bne .column
        bra keys

; the Thor's board
board:  lea t_thor,a0
        moveq #8,d0
        bsr line
        clr.b CONTA
        move.b #7,PORTA         ; the drives and the side are outputs
        move.b #4,CONTA
        move.b #$FD,PORTA       ; the first drive
        move.b PORTA,d0
        and.b #7,d0
        cmp.b #5,d0
        beq .port
        addq.w #1,d7
.port:  move.b #$5A,WD+1
        moveq #100,d0
.settle: dbra d0,.settle
        cmp.b #$5A,WD+1
        beq .disk
        addq.w #1,d7
.disk:  move.b #7,PORTA
        move.b #$20,TIMEREG     ; its battery's memory
        move.b #$A5,TIMEVAL
        cmp.b #$A5,TIMEVAL
        beq .time
        addq.w #1,d7
.time:  clr.b CONTB
        move.b #$FF,PORTB
        move.b #$34,CONTB
        tst.b PORTB
        lea t_title,a0
.print: move.b (a0)+,d0
        beq .printed
        not.b d0
        move.b d0,PORTB
        tst.b STROBE
        tst.b CONTB
        bmi .taken
        addq.w #1,d7
.taken: tst.b PORTB
        bra .print
.printed: bsr verdict
        bsr space
        move.b #1,SCSI+8        ; the first drive
        moveq #100,d0
.select: dbra d0,.select
        move.b SCSI+8,d0
        bsr hex2
        bsr space
        moveq #30,d0            ; the keyboard's test of itself
        bsr wait
        move.b #$5F,SERIAL
        move.b #$5C,SERIAL
        move.b #$EE,SERIAL+8    ; echo
        move.l #$1C5C1C5C,SERIAL
        moveq #10,d1
.high:  btst #3,SERIAL
        beq .high
.low:   btst #3,SERIAL
        bne .low
        dbra d1,.high
        move.b #$5F,SERIAL
        move.b #$5C,SERIAL
.echo:  btst #0,SERIAL
        beq .echo
        move.b SERIAL+8,d0
        cmp.b #$EE,d0
        beq .heard
        addq.w #1,d7
.heard: bsr hex2
        bsr space
        bra verdict

choices: db $08,$88,$80,$02,$00
        align 2

; D0 frames
wait:   move.w FRAMES,d1
.same:  cmp.w FRAMES,d1
        beq .same
        subq.w #1,d0
        bne wait
        rts

; Sends D0 to the 8049 and returns what it sends back, both the highest bit first. For each bit there is a start bit, the
; bit itself and a stop bit.
ipc:    moveq #7,d1
.bit:   moveq #4,d2
        lsl.b #1,d0
        bcc .send
        moveq #6,d2
.send:  move.b d2,LINK
.busy:  move.b STATUS,d2
        btst #6,d2
        bne .busy
        lsl.b #1,d2
        roxl.b #1,d3
        dbra d1,.bit
        move.b d3,d0
        rts

frame:  move.b #$1F,PENDING
        addq.w #1,FRAMES
        rte
called: addq.w #1,CALLS
        rte

; a letter in both of the colours' bytes
show:   sub.w #' ',d0
        lsl.w #3,d0
        lea font,a0
        adda.w d0,a0
        lea SCREEN,a1
        mulu #128*11,d2
        adda.l d2,a1
        add.w d1,d1
        adda.w d1,a1
        moveq #7,d3
.row:   move.b (a0)+,d0
        move.b d0,(a1)
        move.b d0,1(a1)
        lea 128(a1),a1
        dbra d3,.row
        rts

        include "../common/ram68000.asm"
        include "../common/text68000.asm"
t_title: db "VITRINE TESTS THE SINCLAIR QL",0
t_ram:  db "RAM 20000 TO 40000 ",0
t_more: db " AND TO ",0
t_none: db "NONE",0
t_clock: db "CLOCK ",0
t_loops: db " LOOPS A FRAME ",0
t_serial: db "SERIAL ",0
t_frames: db " FRAMES STATUS ",0
t_ipc:  db "8049 ",0
t_card: db "TRUMP CARD ",0
t_thor: db "THOR ",0
t_sound: db "SOUND ",0
t_done: db "DONE",0
t_ready: db "READY",0
t_keys: db "KEYS ",0
font:   font 8
