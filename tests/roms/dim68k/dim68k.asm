; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; A boot ROM of our own for the Micro Craft Dimension 68000. It takes itself out of the first 64K, sets the 6845 for 25
; rows of 80 characters, counts the memory in steps of 128K and tests it, times a loop by the DUART's counter, sends a
; character and watches it leave, asks the disk controller about its first drive and sends the head to track 0, gives
; the printer a letter, plays a note, and shows every byte that the keyboard sends. F1 a second time gives a picture in dots: sixteen
; bars of colour, two shades of them in some bytes, over lines of single dots without colour. What it finds is text in the main
; memory at &2000, which is also where the 6845 reads the picture from.
        cpu 68000

; ---- the machine ----
video equ $FF8001       ; 6845 address; 2 further its data, 4 the picture's high byte, 8 the video control
duart equ $FFC401       ; MC68681, its sixteen registers two apart
speaker equ $FFC800
fdc_flag equ $FFD000    ; bit 7 low while the controller asks
fdc equ $FFD001         ; uPD765 status; 2 further its data, 4 the drives' register
strobe equ $FFD801
switch equ $FFDC00

; ---- memory ----
vars equ $1000
text_at equ vars
line_at equ vars+4
stack equ $1F00
screen equ $2000
dots equ $20000         ; the picture in dots: four pieces of 16K, one for each line of a row
tested equ $4000        ; the memory test starts above the picture

        org $FF0000
        dwbe stack>>16,stack&$FFFF
        dwbe start>>16,start&$FFFF

start:  move.w #$2700,sr
        tst.b switch            ; the RAM into the first 64K
        lea crtc,a0
        moveq #0,d0
.crtc:  move.b d0,video
        move.b (a0)+,video+2
        addq.b #1,d0
        cmp.b #16,d0
        bne .crtc
        move.b #0,video+4
        move.b #$80,video+8     ; text, 8 dots at 14 MHz, the screen on
        lea stack,sp
        lea 8,a1
        moveq #61,d0
.vector: move.l #unexpected,(a1)+
        dbra d0,.vector
        lea screen,a1
        move.w #499,d0
.blank: move.l #$20202020,(a1)+
        dbra d0,.blank
        move.l #screen,line_at
        move.l #screen,text_at

        lea t_title,a0
        bsr print
        bsr newline

; the memory: its size by a long word in every 128K, then every long word above the picture with its own address
        lea t_memory,a0
        bsr print
        lea 0,a0
.size:  adda.l #$20000,a0
        cmpa.l #$FE0000,a0
        beq .sized
        move.l #$12345678,(a0)
        cmp.l #$12345678,(a0)
        beq .size
.sized: move.l a0,d6
        move.l d6,d0
        lsr.l #8,d0
        lsr.l #2,d0
        bsr hex4
        moveq #0,d7
        lea tested,a1
.fill:  move.l a1,(a1)+
        cmpa.l a0,a1
        bne .fill
        lea tested,a1
.check: move.l (a1),d0
        cmp.l a1,d0
        bne .bad
        addq.l #4,a1
        cmpa.l a0,a1
        bne .check
        bra .good
.bad:   moveq #1,d7
.good:  lea t_good,a0
        tst.w d7
        beq .say
        lea t_bad,a0
.say:   bsr print
        bsr newline

; the DUART: channel A as the ROM sets it for the keyboard, and its counter for 10 ms of the crystal's sixteenth
        move.b #$20,duart+4
        move.b #$30,duart+4
        move.b #$10,duart+4
        move.b #$13,duart
        move.b #$07,duart
        move.b #$44,duart+2
        move.b #$05,duart+4
        move.b #$30,duart+8
        move.b #$09,duart+12
        move.b #$00,duart+14
        lea t_timer,a0
        bsr print
        tst.b duart+28          ; it starts
        moveq #0,d2
.count: addq.l #1,d2
        btst #3,duart+10
        beq .count
        tst.b duart+30
        move.w d2,d0
        bsr hex4
        bsr newline

; a character out of channel A: the status as it goes, and when it has gone
        lea t_serial,a0
        bsr print
        move.b #$55,duart+6
        move.b duart+2,d0
        bsr hex2
        move.l #$40000,d1
.gone:  btst #3,duart+2
        bne .sent
        subq.l #1,d1
        bne .gone
.sent:  move.b duart+2,d0
        bsr hex2
        bsr newline

; the disk controller: the first drive's status, then its head to track 0
        lea t_disk,a0
        bsr print
        move.b #$01,fdc+4       ; the motors
        move.b fdc_flag,d0
        bsr hex2
        moveq #4,d0
        bsr fdc_put
        moveq #0,d0
        bsr fdc_put
        bsr fdc_get
        bsr hex2
        moveq #7,d0
        bsr fdc_put
        moveq #0,d0
        bsr fdc_put
        move.l #$40000,d1
.seek:  tst.b fdc_flag
        bpl .found
        subq.l #1,d1
        bne .seek
.found: moveq #8,d0
        bsr fdc_put
        bsr fdc_get
        bsr hex2
        bsr fdc_get
        bsr hex2
        move.b #$00,fdc+4
        bsr newline

; the printer: its line that says it is ready, a letter on the DUART's output pins, and the strobe
        lea t_printer,a0
        bsr print
        move.b duart+26,d0
        bsr hex2
        move.b #$FF,duart+30
        move.b #$41,duart+28
        tst.b strobe
        bsr newline

; a note
        move.w #199,d1
.note:  tst.b speaker
        move.w #600,d0
.half:  dbra d0,.half
        dbra d1,.note

        lea t_keys,a0
        bsr print
        moveq #0,d7
.keys:  btst #0,duart+2
        beq .keys
        move.b duart+6,d0
        cmp.b #$50,d0           ; F1 pressed
        bne .show
        addq.w #1,d7
        cmp.w #2,d7
        beq picture
.show:  bsr hex2
        bra .keys

; d3 the piece, a1 where in it, d2 the row, d1 the column
picture: lea dots,a2
        moveq #3,d3
.piece: movea.l a2,a1
        moveq #0,d2
.row:   moveq #0,d1
.column: move.l d1,d0
        divu.w #5,d0
        mulu.w #17,d0           ; a bar's colour in both halves
        cmp.w #40,d2
        bcs .colour
        addq.b #1,d0            ; the right half another
.colour: cmp.w #55,d2
        bcs .put
        move.b d1,d0
        and.w #7,d0
        moveq #1,d4
        lsl.w d0,d4
        move.b d4,d0            ; one dot, a step further on in each byte
.put:   move.b d0,(a1)+
        addq.w #1,d1
        cmp.w #80,d1
        bne .column
        addq.w #1,d2
        cmp.w #60,d2
        bne .row
        adda.l #$4000,a2
        dbra d3,.piece
        lea crtc_dots,a0
        moveq #0,d0
.crtc:  move.b d0,video
        move.b (a0)+,video+2
        addq.b #1,d0
        cmp.b #16,d0
        bne .crtc
        move.b #2,video+4
        move.b #$21,video+8     ; dots at 14 MHz, in colour
.stay:  bra .stay

newline: add.l #80,line_at
        move.l line_at,text_at
        rts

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

; d0 a letter, to the screen
letter: move.l a1,-(sp)
        movea.l text_at,a1
        move.b d0,(a1)
        addq.l #1,text_at
        movea.l (sp)+,a1
        rts

; d0 to the controller when it asks for a byte
fdc_put: move.w #$FFFF,d1
.wait:  move.b fdc,d2
        and.b #$C0,d2
        cmp.b #$80,d2
        beq .give
        dbra d1,.wait
        rts
.give:  move.b d0,fdc+2
        rts

; d0 from the controller, or FF when it has none
fdc_get: move.w #$FFFF,d1
.wait:  move.b fdc,d2
        and.b #$C0,d2
        cmp.b #$C0,d2
        beq .take
        dbra d1,.wait
        move.b #$FF,d0
        rts
.take:  move.b fdc+2,d0
        rts

unexpected: move.w #$2700,sr
        lea t_unexpected,a0
        bsr print
.stop:  stop #$2700
        bra .stop

; the 6845's sixteen registers: 112 characters and 31 rows of 9 lines in all, 80 by 25 shown, the picture at &2000 and
; the cursor out of it
crtc:   db $6F,$50,$5A,$06,$1E,$00,$19,$1B,$00,$08,$20,$00,$20,$00,$3F,$FF
; 60 rows of 4 lines, and the white dots from row 55 on
crtc_dots: db $6F,$50,$5A,$06,$44,$03,$3C,$40,$00,$03,$00,$00,$00,$00,$11,$30
t_title: db "VITRINE DIMENSION 68000 TEST",0
t_memory: db "MEMORY ",0
t_good: db "KB HEX GOOD",0
t_bad:  db "KB HEX BAD",0
t_timer: db "TIMER ",0
t_serial: db "SERIAL ",0
t_disk: db "DISK ",0
t_printer: db "PRINTER ",0
t_keys: db "KEYS ",0
t_unexpected: db " UNEXPECTED",0
