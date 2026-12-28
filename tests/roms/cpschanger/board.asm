; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The 68000's program of Vitrine's own test boards for the CPS Changer: one with the first kind of sound, one with
; QSound, which KIND tells apart; build.py puts it there. It says:
;   VRAM, RAM   what it wrote is there again
;   MULTIPLY    the CPS-B's product
;   LOOPS       in a picture, which the DMA makes fewer
;   SOUND       on the QSound board: the Z80's tests, and its interrupts in 60 pictures
;   EEPROM      on the QSound board: a byte that comes back
;   PADS        the ports' lines, until every one has been seen
; Below are the three scrolls and the sprites: turned, in blocks, moving, waving by the line, and hidden by the pens under
; them.
        cpu 68000
PADS    equ $800000
SYSTEM  equ $800018
CPSA    equ $800100
CPSB    equ $800140
TELL    equ $800180
KICKS   equ $800176
VIDEO   equ $900000
TEXT    equ $904000             ; scroll 1
TILES   equ $908000             ; scroll 2
LARGE   equ $90C000             ; scroll 3
OBJECTS equ $910000
WAVES   equ $911000
COLORS  equ $914000
SHARED  equ $F18000
SHARED2 equ $F1E000
PORT3   equ $F1C000
SERIAL  equ $F1C006
VARS    equ $FF8000
TICKS   equ VARS                ; the blank's interrupts
COLUMN  equ VARS+2              ; where the next letter goes
ROW     equ VARS+4
SEEN    equ VARS+8              ; the ports' lines that were on: pads, system, the third
LOGAT   equ VARS+16
LOG     equ VARS+$100
STACK   equ $FFFF00

        org 0
        dwbe STACK>>16,STACK&$FFFF
        dwbe 0,start
        dwbe 0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault
        dwbe 0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault
        dwbe 0,fault,0,fault,0,fault,0,fault,0,blank,0,fault,0,fault,0,fault,0,fault,0,fault
        org $180
KIND:   dwbe 0                  ; 1 for QSound

start:  move.w #$2700,sr
        lea $FF0000,a0          ; all of the RAM, with a number of its own in each word
        move.w #$7FFF,d0
.fill:  move.w d0,(a0)+
        dbra d0,.fill
        moveq #0,d7
        lea $FF0000,a0
        move.w #$7FFF,d0
.check: cmp.w (a0)+,d0
        beq .same
        moveq #1,d7
.same:  dbra d0,.check
        lea STACK,sp
        move.w d7,d6
        lea VIDEO,a0            ; the picture's 192K
        moveq #2,d1
.vbank: move.w #$FFFF,d0
.vfill: move.w d0,(a0)+
        dbra d0,.vfill
        dbra d1,.vbank
        moveq #0,d7
        lea VIDEO,a0
        moveq #2,d1
.vnext: move.w #$FFFF,d0
.vcheck: cmp.w (a0)+,d0
        beq .vsame
        moveq #1,d7
.vsame: dbra d0,.vcheck
        dbra d1,.vnext
; empty it: tiles of code 0 are clear
        lea VIDEO,a0
        move.w #$BFFF,d0
.clear: clr.l (a0)+
        dbra d0,.clear
        lea VARS,a0
        move.w #$FFF,d0
.vars:  clr.w (a0)+
        dbra d0,.vars
        move.l #LOG,LOGAT
        move.w #1,ROW
        move.w #1,COLUMN

        bsr colors
        lea registers,a0
        lea CPSA,a1
        moveq #17,d0
.regs:  move.w (a0)+,(a1)+
        dbra d0,.regs
        move.w #$3F,CPSB+$30
        move.w #0,CPSB+$28
        move.w #$7F00,CPSB+$2A  ; group 1: the right half of the slope is over the sprites
        move.w #0,CPSB+$2C
        move.w #0,CPSB+$2E
        move.w #$12CE,CPSB+$26  ; scroll 1, the sprites, scroll 2, scroll 3
        move.w #$9140,CPSA+$0A
        bsr pictures
        move.w #$2000,sr

        lea t_title,a0
        bsr print
        lea t_vram,a0
        bsr verdict
        move.w d6,d7
        lea t_ram,a0
        bsr verdict
        moveq #0,d7
        move.w #$1234,CPSB+0
        move.w #$5678,CPSB+2
        cmp.w #$0060,CPSB+4
        bne .wrong
        cmp.w #$0626,CPSB+6
        beq .right
.wrong: moveq #1,d7
.right: lea t_multiply,a0
        bsr verdict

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

        lea t_sound,a0
        bsr print
        tst.w KIND
        bne .later
        lea t_heard,a0
        bsr print
        bra controls
.later: move.w SHARED+$20,d0    ; the Z80 says G when it has done its tests
        cmp.b #'G',d0
        beq .good
        bsr frame
        cmp.w #400,TICKS
        bcs .later
.good:  move.w SHARED+$20,d0
        bsr letter
        moveq #32,d0
        bsr letter
        clr.w SHARED2+$10       ; its interrupts
        moveq #59,d2
.sixty: bsr frame
        dbra d2,.sixty
        move.w SHARED2+$10,d0
        bsr hex2
        bsr eeprom

; the controllers, for ever
controls:
        lea t_pads,a0
        bsr print
.pads:  bsr frame
        move.w #7,COLUMN
        lea SEEN,a2
        move.w PADS,d0
        bsr port
        bsr hex4
        moveq #32,d0
        bsr letter
        move.w SYSTEM,d0
        lsr.w #8,d0
        or.w #$FF00,d0
        bsr port
        bsr hex2
        moveq #32,d0
        bsr letter
        move.w KICKS,d0
        tst.w KIND
        beq .third
        move.w PORT3,d0
.third: bsr port
        bsr hex2
        bsr move
        lea wanted,a0
        tst.w KIND
        beq .which
        addq.l #6,a0
.which: lea SEEN,a1
        move.l (a0)+,d0
        cmp.l (a1)+,d0
        bne .pads
        move.w (a0)+,d0
        cmp.w (a1)+,d0
        bne .pads
        lea t_all,a0
        bsr print
.done:  bsr frame
        bsr move
        bra .done
; remembers what is on in D0's port, and keeps the letters of it out of the log
port:   move.w d0,d1
        not.w d1
        or.w d1,(a2)+
        move.l #LOG+$400,LOGAT
        rts

; ---- the pictures ----
colors: lea COLORS,a0           ; every pen of every palette its own
        moveq #0,d0
.each:  move.w d0,d1
        mulu #$0357,d1
        and.w #$0FFF,d1
        or.w #$F000,d1
        move.w d1,(a0)+
        addq.w #1,d0
        cmp.w #$C00,d0
        bne .each
        move.w #$F004,-2(a0)    ; behind everything
        move.w #$FFFF,COLORS+$402       ; the letters
        lea COLORS+$820,a0      ; scroll 2's second: white at sixteen brightnesses
        lea COLORS+$840,a1      ; and its third: sixteen greys
        moveq #0,d0
        moveq #0,d1
.greys: move.w d0,d2
        ror.w #4,d2
        or.w #$0FFF,d2
        move.w d2,(a0)+
        move.w d1,d2
        or.w #$F000,d2
        move.w d2,(a1)+
        add.w #$0111,d1
        addq.w #1,d0
        cmp.w #16,d0
        bne .greys
        rts

pictures:
        lea scroll2,a0
.next:  move.w (a0)+,d0
        bmi .large
        lea TILES,a1
        add.w d0,a1
        move.w (a0)+,(a1)+
        move.w (a0)+,(a1)+
        bra .next
.large: lea scroll3,a0
.more:  move.w (a0)+,d0
        bmi .waves
        lea LARGE,a1
        add.w d0,a1
        move.w (a0)+,(a1)+
        move.w (a0)+,(a1)+
        bra .more
.waves: lea WAVES+216*2,a1      ; the last lines
        moveq #15,d0
.wave:  move.w d0,d1
        and.w #7,d1
        move.w d1,(a1)+
        dbra d0,.wave
move:   lea objects,a0          ; all of them, one row to the right in each picture
        lea OBJECTS,a1
        move.w TICKS,d1
        and.w #63,d1
        moveq #5,d0
.each:  move.w (a0)+,d2
        cmp.w #3,d0             ; but the last four
        bcs .still
        add.w d1,d2
.still: move.w d2,(a1)+
        move.w (a0)+,(a1)+
        move.w (a0)+,(a1)+
        move.w (a0)+,(a1)+
        dbra d0,.each
        move.w #$FF00,6(a1)
        move.w TICKS,d1
        move.w d1,CPSA+$14      ; and the large tiles to the left
        rts

; ---- the EEPROM: 128 bytes; select, clock and data in bits 7, 6 and 0 ----
eeprom: lea t_eeprom,a0
        bsr print
        move.w #$260,d2         ; 1 00 11xxxxx: writing on, in ten bits
        moveq #9,d3
        bsr send
        bsr leave
        move.w #$283,d2         ; 1 01, address 3
        moveq #9,d3
        bsr send
        move.w #$5A,d2
        moveq #7,d3
        bsr send
        bsr leave
        move.w #$303,d2         ; 1 10, address 3
        moveq #9,d3
        bsr send
        moveq #0,d4
        moveq #7,d3
.bits:  move.w #$80,SERIAL
        move.w #$C0,SERIAL
        move.w SERIAL,d0
        lsl.w #1,d4
        and.w #1,d0
        or.w d0,d4
        dbra d3,.bits
        bsr leave
        move.w d4,d0
        bra hex2
send:   move.w d2,d0            ; D3+1 bits of D2
        lsr.w d3,d0
        and.w #1,d0
        or.w #$80,d0
        move.w d0,SERIAL
        or.w #$40,d0
        move.w d0,SERIAL
        dbra d3,send
        rts
leave:  move.w #0,SERIAL
        rts

; ---- what is used above ----
frame:  move.w TICKS,-(sp)
.wait:  move.w TICKS,d0
        cmp.w (sp),d0
        beq .wait
        addq.l #2,sp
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
        move.w COLUMN,d1
        addq.w #1,COLUMN
        addq.w #8,d1            ; the first that is shown
        lsl.w #7,d1
        add.w d1,a1
        move.w ROW,d1
        addq.w #2,d1
        lsl.w #2,d1
        add.w d1,a1
        move.w d0,(a1)+
        clr.w (a1)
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

blank:  addq.w #1,TICKS
        tst.w KIND
        bne .done
        movem.l d0,-(sp)        ; the first kind of sound: the music at 64, the voice at 0
        move.w TICKS,d0
        and.w #127,d0
        move.w d0,TELL
        movem.l (sp)+,d0
.done:  rte
fault:  lea t_fault,a0
        bsr print
.stop:  bra .stop

registers:
        dwbe $9100,$9040,$9080,$90C0,$9110,$9140,0,0,0,0,0,0,0,0,0,0,0,$0F
; the place in the map, the tile, the colours: 20h turns it left to right, 40h upside down, 80h is a group
scroll2: dwbe (9+4*16)*4,$81,0,(9+5*16)*4,$81,$21,(9+6*16)*4,$81,$42,(9+7*16)*4,$81,$63
        dwbe (9+9*16)*4,$80,1,(9+10*16)*4,$80,2,(9+11*16)*4,$80,$81,(9+12*16)*4,$80,$22
        dwbe (13+4*16)*4,$81,4,(13+5*16)*4,$81,5,(13+6*16)*4,$81,6,(13+7*16)*4,$81,7
        dwbe (13+8*16)*4,$81,4,(13+9*16)*4,$81,5,(13+10*16)*4,$81,6,(13+11*16)*4,$81,7
        dwbe $FFFF
scroll3: dwbe (5+4*8)*4,$40,0,(5+6*8)*4,$40,$21,(5+8*8)*4,$40,$42,(5+10*8)*4,$40,$63
        dwbe $FFFF
; six of them: x, y, the tile, the colours with the rows and columns
objects: dwbe 80,170,$90,$1101,130,176,$90,$1122,180,182,$90,$1143
        dwbe 236,148,$90,4,250,150,$91,5,430,40,$92,$1006
wanted: dwbe $7F7F,$0033,$0077,$FFFF,$00FF,$0000

t_title: db "VITRINE TEST, CPS CHANGER",10,0
t_vram: db 10,"VRAM     ",0
t_ram:  db 10,"RAM      ",0
t_multiply: db 10,"MULTIPLY ",0
t_loops: db 10,"LOOPS    ",0
t_sound: db 10,"SOUND    ",0
t_heard: db "HEARD ONLY",0
t_eeprom: db 10,"EEPROM   ",0
t_pads: db 10,"PADS  ",0
t_all:  db "  ALL SEEN",0
t_good: db "GOOD",0
t_bad:  db "BAD",0
t_fault: db 10,"FAULT",0
        align 2
