; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; A boot ROM of our own for the Corvus Concept. It tests the static RAM and the main memory above the picture, reads the
; boot switches, times a loop by the 6522's first timer and its interrupt, reads the clock chip's date, the two serial
; chips' status and the slots' requests, names the card in slot 4 by its PROM and asks its WD1793 to find track 0, plays
; a note through the 6522's shift register, and shows every byte that the keyboard sends. All it finds is drawn on
; the screen in our own letters, and kept as text in the static RAM for test.json.
;
; The picture's memory is scanned from its far end: the first byte is the right end of the bottom line, with its
; lowest bit leftmost. So the letters are mirrored, a letter's next row is 96 bytes down, and the next letter a byte down.
        cpu 68000

; ---- the machine: each device is on the odd bytes ----
card equ $030081        ; slot 4's card: its own register, and 16 further the WD1793's four
card_rom equ $030801    ; and its PROM
requests equ $030A01    ; the slots' interrupt requests
clock_data equ $030C01  ; the clock's register that the latch chose
keys equ $030F01        ; the keyboard's 6551: data, status, command, control
serial0 equ $030F21
serial1 equ $030F41
via equ $030F61         ; the 6522's sixteen
clock_latch equ $030F81
screen equ $080000
row_bytes equ 96
rows equ 560
font_first equ 32

; ---- memory ----
vars equ $400
ticks equ vars          ; the timer's interrupts
line_at equ vars+4      ; of the screen
at equ vars+8
text_at equ vars+12
key equ vars+16         ; the keyboard's last byte
have equ vars+17
text equ $800           ; everything that was written
stack equ $F00
first_line equ screen+551*row_bytes+93

        org $010000
        dwbe 0,stack
        dwbe start>>16,start&$FFFF

start:  move.w #$2700,sr
        moveq #0,d7             ; what went wrong
; the static RAM, without a stack: every word with its own address
        lea 8,a0
.fill:  move.w a0,(a0)+
        cmpa.l #$1000,a0
        bne .fill
        lea 8,a0
.check: move.w (a0),d0
        cmp.w a0,d0
        bne .bad
        addq.l #2,a0
        cmpa.l #$1000,a0
        bne .check
        bra .good
.bad:   moveq #1,d7
.good:  lea stack,sp
        lea 8,a1
        moveq #61,d0
.vector: move.l #unexpected,(a1)+
        dbra d0,.vector
        move.l #irq5,$74
        move.l #irq6,$78
        lea vars,a1
        moveq #9,d0
.clear: clr.w (a1)+
        dbra d0,.clear
        lea text,a1
        move.w #$1FF,d0
.blank: clr.w (a1)+
        dbra d0,.blank
        lea screen,a1           ; a dark screen
        move.w #rows*row_bytes/4-1,d0
.dark:  clr.l (a1)+
        dbra d0,.dark
        move.l #first_line,line_at
        move.l #first_line,at
        move.l #text,text_at

        lea t_title,a0
        bsr print
        bsr newline
        lea t_static,a0
        bsr print
        bsr verdict

; the main memory above the picture: every long word with its own address
        moveq #0,d7
        lea screen+rows*row_bytes,a0
.mfill: move.l a0,(a0)+
        cmpa.l #$100000,a0
        bne .mfill
        lea screen+rows*row_bytes,a0
.mcheck: move.l (a0),d0
        cmp.l a0,d0
        bne .mbad
        addq.l #4,a0
        cmpa.l #$100000,a0
        bne .mcheck
        bra .mgood
.mbad:  moveq #1,d7
.mgood: lea t_memory,a0
        bsr print
        bsr verdict

; the switches on the 6522's two ports, which are all inputs after a reset
        lea t_switches,a0
        bsr print
        move.b via,d0
        bsr hex2
        move.b via+2,d0
        bsr hex2
        bsr newline

; the first timer every 10 ms, by its interrupt at level 5
        lea t_timer,a0
        bsr print
        move.b #$40,via+22      ; it runs on
        move.b #$F2,via+8
        move.b #$27,via+10
        move.b #$C0,via+28
        move.w #$2000,sr
.first: tst.w ticks
        beq .first
        move.w ticks,d1
        moveq #0,d2
.count: addq.l #1,d2
        cmp.w ticks,d1
        beq .count
        move.w d2,d0
        bsr hex4
        bsr newline

; the clock chip: the month and the day it was started at
        lea t_clock,a0
        bsr print
        moveq #12,d0
        bsr clock
        moveq #11,d0
        bsr clock
        moveq #32,d0
        bsr letter
        moveq #9,d0
        bsr clock
        moveq #8,d0
        bsr clock
        bsr newline

        lea t_serial,a0
        bsr print
        move.b serial0+2,d0
        bsr hex2
        move.b serial1+2,d0
        bsr hex2
        move.b requests,d0
        bsr hex2
        bsr newline

; slot 4: the card's name, its register, and the head sent to track 0
        lea t_card,a0
        bsr print
        lea card_rom,a0
        moveq #7,d1
.name:  move.b (a0),d0
        bsr letter
        addq.l #2,a0
        dbra d1,.name
        moveq #32,d0
        bsr letter
        move.b card,d0
        bsr hex2
        move.b #$C0,card        ; the first drive, 8 inches, single density
        move.b #$0B,card+16
        move.l #$20000,d1
.seek:  btst #1,card
        bne .found
        subq.l #1,d1
        bne .seek
.found: move.b card,d0
        bsr hex2
        move.b card+16,d0
        bsr hex2
        move.b card+18,d0
        bsr hex2
        bsr newline

; a note: the shift register sends 00001111 for ever, at the second timer's pace
        move.b #$50,via+22
        move.b #60,via+16
        move.b #$0F,via+20
        move.w ticks,d1
        add.w #20,d1
.note:  cmp.w ticks,d1
        bne .note
        move.b #$40,via+22

; the keyboard: 600 baud, and an interrupt at level 6 for each byte
        move.b keys+2,d0
        move.b keys,d0
        move.b #$17,keys+6
        move.b #$09,keys+4
        lea t_keys,a0
        bsr print
.keys:  tst.b have
        beq .keys
        move.w #$2700,sr
        move.b key,d0
        clr.b have
        move.w #$2000,sr
        bsr hex2
        bra .keys

; d0 one of the clock's registers, as a digit
clock:  or.b #$10,d0
        move.b d0,clock_latch
        and.b #$0F,d0
        move.b d0,clock_latch   ; the address is taken as the strobe falls
        move.b clock_data,d0
        and.w #15,d0
        bra digit

; "GOOD", or "BAD" if d7 isn't 0, and a new line
verdict: lea t_good,a0
        tst.w d7
        beq .say
        lea t_bad,a0
.say:   bsr print

newline: sub.l #row_bytes*10,line_at
        move.l line_at,at
        clr.b d0
        bra note

; a0 the text, which ends with 0
print:  move.b (a0)+,d0
        beq .end
        bsr letter
        bra print
.end:   rts

; Each number has a space after it.
hex4:   move.w d0,-(sp)
        lsr.w #8,d0
        bsr digits
        move.w (sp)+,d0
hex2:   bsr digits
        move.l d0,-(sp)
        moveq #32,d0
        bsr letter
        move.l (sp)+,d0
        rts
digits: move.l d0,-(sp)
        lsr.b #4,d0
        bsr digit
        move.l (sp),d0
        bsr digit
        move.l (sp)+,d0
        rts
digit:  and.w #15,d0
        cmp.w #10,d0
        bcs .number
        addq.w #7,d0
.number: add.w #48,d0

; d0 a letter
letter: movem.l d0-d1/a0-a1,-(sp)
        and.w #$7F,d0
        bsr note
        sub.w #font_first,d0
        lsl.w #3,d0
        lea font,a0
        adda.w d0,a0
        movea.l at,a1
        subq.l #1,at
        moveq #7,d1
.row:   move.b (a0)+,(a1)
        suba.l #row_bytes,a1
        dbra d1,.row
        movem.l (sp)+,d0-d1/a0-a1
        rts
note:   move.l a1,-(sp)
        movea.l text_at,a1
        move.b d0,(a1)
        addq.l #1,text_at
        movea.l (sp)+,a1
        rts

; ---- the interrupts ----
irq5:   tst.b via+8             ; the timer's flag
        addq.w #1,ticks
        rte

irq6:   tst.b keys+2            ; the 6551's
        move.b keys,key
        move.b #1,have
        rte

unexpected: move.w #$2700,sr
        lea t_unexpected,a0
        bsr print
.stop:  stop #$2700
        bra .stop

t_title: db "VITRINE CONCEPT TEST",0
t_static: db "STATIC RAM ",0
t_memory: db "MEMORY ",0
t_good: db "GOOD",0
t_bad:  db "BAD",0
t_switches: db "SWITCHES ",0
t_timer: db "TIMER ",0
t_clock: db "CLOCK ",0
t_serial: db "SERIAL AND SLOTS ",0
t_card: db "CARD ",0
t_keys: db "KEYS ",0
t_unexpected: db " UNEXPECTED",0
font:   font 8,mirror
