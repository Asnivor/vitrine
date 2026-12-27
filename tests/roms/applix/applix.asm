; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our own ROM for the Applix 1616. It finds and tests the memory, sets the 6845 up and shows both kinds of picture, times a
; loop by the field's interrupt, talks to the disk card, whose program is ours too (card.asm), sounds both loudspeakers
; with the converter and the 6522's square wave, and shows the keyboard's codes and the joystick, which the same converter
; measures. The words are in ASCII from $1000 on, 80 to a row.
        cpu 68000
PALETTE equ $600000             ; four of them, 32 bytes apart
CONVERT equ $600081
PICTURE equ $600101             ; the border's colour, and which 32K
CHANNEL equ $600181             ; where the converter's output goes, and what it is compared with
SERIAL  equ $700000
INPUTS  equ $700081
VIA     equ $700100
CRTC    equ $700180
CARD    equ $FFFFC1             ; its byte, and at 8 and 10 on whether there is one to take and room for one
VARS    equ $800
CURSOR  equ VARS
FIELDS  equ VARS+4
WAVES   equ VARS+6
LATEST  equ VARS+8              ; the last sixteen codes
SCREEN  equ VARS+28             ; where the picture's 32K are
WORDS   equ $1000
COLUMNS equ 80
STACK   equ $6000

        org $500000
        dwbe 0,STACK,start>>16,start&$FFFF
start:  move.w #$2700,sr
        move.b #$C0,CHANNEL     ; (after a write the ROM is no longer everywhere)
        lea STACK,sp
        move.l #.end,8
        lea $80000,a0           ; the memory ends where there is a bus error
.more:  tst.b (a0)
        adda.l #$80000,a0
        cmpa.l #$500000,a0
        bne .more
.end:   movea.l a0,a1
        suba.l #$80000,a1       ; the board's own 512K are there twice
        moveq #0,d7
        lea 0,a0
        moveq #4,d4
        cmpa.l #$80000,a1
        beq .test
        move.l #132,d4
.test:  lea .tested,a6
        bra ramtest
.tested: lea STACK,sp
        lea WORDS,a0
.blank: move.l #$20202020,(a0)+
        cmpa.l #WORDS+25*COLUMNS,a0
        bne .blank
        move.l a1,d0
        sub.l #$8000,d0
        move.l d0,SCREEN
        move.l #unexpected,$70
        move.l #unexpected,$6C
        move.l #interrupt,$68
        move.w d7,-(sp)
        move.l a1,-(sp)
        moveq #0,d7

; 80 characters of a line's 120, 50 rows of four lines of a field's 78
        lea crtc,a0
        moveq #0,d0
.register: move.b d0,CRTC
        move.b (a0)+,CRTC+2
        addq.w #1,d0
        cmp.w #14,d0
        bne .register
        move.b #0,PALETTE
        move.b #9,PALETTE+32
        move.b #5,PALETTE+64
        move.b #15,PALETTE+96
        move.b #$F6,VIA+2
        move.b #$FE,VIA+6       ; sixteen colours; the keyboard may send, and no tape
        move.b #0,VIA+4
        move.b #$04,VIA+24      ; the field's pulse as it begins
        move.b #$0C,VIA+22      ; the keyboard's bits by its own clock
        move.b #$81,VIA+28
        move.w #$2000,sr
        movea.l SCREEN,a0
        moveq #0,d0
.fill:  move.w d0,(a0)+         ; every pair of dots
        addq.w #1,d0
        cmp.w #$4000,d0
        bne .fill
        moveq #0,d2
.border: move.b d2,d0
        lsl.b #4,d0
        or.b #$0F,d0
        move.b d0,PICTURE
        moveq #4,d0
        bsr wait
        addq.b #1,d2
        cmp.b #16,d2
        bne .border
        move.b #$FE,VIA+2       ; four colours
        moveq #30,d0
        bsr wait
        movea.l SCREEN,a0
        move.w #$1FFF,d0
.clear: clr.l (a0)+
        dbra d0,.clear
        move.b #$2F,PICTURE

        lea t_title,a0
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
        lea t_loops,a0
        moveq #3,d0
        bsr line
        moveq #1,d0
        bsr wait
        move.w FIELDS,d1
        moveq #0,d0
.count: addq.l #1,d0
        cmp.w FIELDS,d1
        beq .count
        bsr hex4
        lea t_serial,a0
        bsr print
        move.b SERIAL,d0
        bsr hex2
        move.b SERIAL+4,d0
        bsr hex2

; the card sends how many faults it found, and then the opposite of each byte
        lea t_card,a0
        moveq #4,d0
        bsr line
        bsr from_card
        move.b d0,d7
        moveq #$55,d2
.byte:  tst.b CARD+10
        bpl .byte
        move.b d2,CARD
        bsr from_card
        not.b d0
        cmp.b d2,d0
        beq .same
        addq.w #1,d7
.same:  add.b #$35,d2
        cmp.b #$55,d2
        bne .byte
        bsr verdict

; the right loudspeaker and then the left: ramps, and then the 6522's square wave by its interrupts
        lea t_sound,a0
        moveq #5,d0
        bsr line
        move.b #$80,CHANNEL
        bsr ramps
        move.b #$90,CHANNEL
        bsr ramps
        move.l #wave,$70
        move.b #$CC,VIA+22      ; the first timer over and over, on PB7
        move.b #lo(375),VIA+8
        move.b #hi(375),VIA+10
        move.b #$FA,VIA+2
        moveq #20,d0
        bsr wait
        move.b #$FE,VIA+2
        move.b #$C0,CHANNEL
        lea t_waves,a0
        bsr print
        move.w WAVES,d0
        bsr hex4
        lea t_ready,a0
        moveq #7,d0
        bsr line

keys:   lea t_keys,a0
        moveq #9,d0
        bsr line
        lea LATEST,a0
        moveq #15,d1
.show:  move.b (a0)+,d0
        bsr hex2
        bsr space
        dbra d1,.show
        lea t_stick,a0
        moveq #10,d0
        bsr line
        move.b #$C7,CHANNEL
        bsr measure
        move.b #$C6,CHANNEL
        bsr measure
        move.b INPUTS,d0
        and.b #$8E,d0
        bsr hex2
        bra keys

; The converter goes down from the top until it isn't above the stick any more: eight steps.
measure: move.b #0,d2
        move.b #$80,d1
.bit:   or.b d1,d2
        move.b d2,CONVERT
        btst #0,INPUTS
        beq .keep
        eor.b d1,d2
.keep:  lsr.b #1,d1
        bne .bit
        move.b d2,d0
        bsr hex2
        bra space

from_card: tst.b CARD+8
        bpl from_card
        move.b CARD,d0
        rts

ramps:  moveq #8,d2
.ramp:  move.w #$1800,d1
        move.b #$40,d0
.step:  move.b d0,CONVERT
        add.b d2,d0
        and.b #$7F,d0
        dbra d1,.step
        lsl.b #1,d2
        cmp.b #64,d2
        bne .ramp
        rts

wait:   move.w FIELDS,d1        ; D0 fields
.same:  cmp.w FIELDS,d1
        beq .same
        subq.w #1,d0
        bne wait
        rts

; The field's pulse, or a code from the keyboard, whose lowest bit comes first
interrupt:
        movem.l d0-d2/a0,-(sp)
        btst #0,VIA+26
        beq .keyboard
        move.b #1,VIA+26
        addq.w #1,FIELDS
.keyboard:
        btst #2,VIA+26
        beq .end
        lea LATEST,a0
        moveq #14,d1
.move:  move.b 1(a0),(a0)+
        dbra d1,.move
        move.b VIA+20,d0
        moveq #7,d1
.turn:  lsr.b #1,d0
        roxl.b #1,d2
        dbra d1,.turn
        move.b d2,(a0)
.end:   movem.l (sp)+,d0-d2/a0
        rte
wave:   move.b #$DE,VIA+2       ; the line that lets go of the interrupt
        move.b #$FA,VIA+2
        move.w d0,-(sp)
        addq.w #1,WAVES
        move.w WAVES,d0
        and.b #1,d0
        lsl.b #6,d0
        move.b d0,CONVERT
        move.w (sp)+,d0
        rte
unexpected: bra unexpected

; the letter D0 at column D1 of row D2, each dot two bits wide, each of four lines 8K after the one above
show:   sub.w #' ',d0
        lsl.w #3,d0
        lea font,a0
        adda.w d0,a0
        movea.l SCREEN,a1
        mulu #320,d2
        adda.l d2,a1
        add.w d1,d1
        adda.w d1,a1
        moveq #7,d3
.row:   move.b (a0)+,d0
        moveq #7,d2
        moveq #0,d1
.dot:   lsl.w #2,d1
        lsl.b #1,d0
        bcc .dark
        addq.w #3,d1
.dark:  dbra d2,.dot
        move.w d1,(a1)
        adda.l #$2000,a1
        cmp.w #4,d3             ; the next row's
        bne .next
        suba.l #$8000-160,a1
.next:  dbra d3,.row
        rts

        include "../common/ram68000.asm"
        include "../common/text68000.asm"
crtc:   db 119,80,96,$88, 77,0,50,63, 0,3,$20,0, 0,0
t_title: db "VITRINE TESTS THE APPLIX 1616",0
t_ram:  db "RAM TO ",0
t_loops: db "LOOPS A FIELD ",0
t_serial: db "  8530 ",0
t_card: db "DISK CARD ",0
t_sound: db "SOUND ",0
t_waves: db "DONE WAVES ",0
t_ready: db "READY",0
t_keys: db "KEYS ",0
t_stick: db "STICK ",0
font:   font 8
