; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; A ROM of our own for the Luxor ABC 1600, in place of its boot ROM. It fills the memory mapper's tables, copies itself
; into the memory and turns the ROM off, starts the picture, writes our letters beside the picture and prints with the
; mover from there, as the real ROM does. Then it tries the memory through a window of the mapper, a page that may not
; be written and one that is not there, the CIO's pins, the loops in a frame, the floppy controller and the keyboard's
; characters, which come by the DART's interrupt.
        cpu 68000

; ---- the machine ----
page0 equ $80000        ; the mapper: a page's word, 2K of addresses further the next
seg0 equ $80003         ; a segment's byte, 32K further the next
task equ $80005
cause equ $80007
window_page equ $E0000  ; the page of the address 60000
video_pages equ $C0000  ; the pages of 40000 to 5FFFF
port_page equ $FF000    ; the pages of 7F000 and 7F800
window equ $60000
video equ $40000
glyphs equ $41060       ; the video memory's line 32 from its dot 768, right of the picture
fdc equ $7F000          ; FD1797: command and status, 2 further the track, 4 the sector, 6 the data
crtc equ $7F100
dart_b equ $7F201       ; the keyboard's channel: control, 2 further its data
dart_a equ $7F205
cio_b equ $7F703
cio_ctl equ $7F707
mover equ $7F800        ; the status; the size and the destination
mover_from equ $7F900
mover_ctl equ $7FA00    ; the mask, 2 the clocks, 3 the flags, 4 the display
latches equ $7FB00      ; the floppy's two

; ---- memory ----
vars equ $4000
text_at equ vars
cur_x equ vars+4
cur_y equ vars+6
faults equ vars+8
key equ vars+9
have equ vars+10
text equ $5000          ; everything that was written
stack equ $7000

        org 0
        dwbe stack>>16,stack&$FFFF
        dwbe start>>16,start&$FFFF

        org $400                ; past the vectors, which the copy in the memory has
start:  move.w #$2700,sr
        move.b #$40,task        ; task 0, the ROM still on
        lea seg0,a0             ; the supervisor's sixteen segments, each with sixteen pages of its own
        moveq #0,d0
.seg:   move.b d0,(a0)
        adda.l #$8000,a0
        addq.b #1,d0
        cmp.b #16,d0
        bne .seg
        lea page0,a0            ; half a megabyte of memory where it is, to be written
        move.w #$4000,d0
.page:  move.w d0,(a0)
        adda.l #$800,a0
        addq.w #1,d0
        cmp.w #$4100,d0
        bne .page
        lea video_pages,a0      ; the video memory's 128K
        move.w #$4200,d0
.vpage: move.w d0,(a0)
        adda.l #$800,a0
        addq.w #1,d0
        cmp.w #$4240,d0
        bne .vpage
        move.w #$43FE,port_page ; the board's chips, two pages of them
        move.w #$43FF,port_page+$800
        lea 0,a0                ; a read finds the ROM and a write the memory under it
        move.w #$FFF,d0
.copy:  move.l (a0),(a0)+
        dbra d0,.copy
        move.b #0,task          ; the ROM off

        lea stack,sp
        lea 8,a1
        move.w #253,d0
.vector: move.l #unexpected,(a1)+
        dbra d0,.vector
        move.l #bus_error,8
        move.l #key_in,$100
        move.l #text,text_at
        move.w #10,cur_x
        move.w #10,cur_y

; the picture: the 6845, and the whole video memory cleared by one move of its first word
        move.b #2,mover_ctl+3
        move.b #0,mover_ctl+2
        lea crtc_values,a0
        moveq #0,d0
.crtc:  move.b d0,crtc
        move.b (a0)+,crtc+1
        addq.b #1,d0
        cmp.b #14,d0
        bne .crtc
        move.b #0,mover_ctl+4
        move.w #$FFFF,mover_ctl
        move.w #0,video
        move.b #$32,mover_ctl+3 ; nothing shown, the source held
        move.w #$0FFF,mover
        move.w #$03FF,mover+2
        move.w #0,mover+4
        move.w #0,mover+6
        move.w #0,mover_from
        move.w #0,mover_from+2
        bsr wait
        move.b #0,mover_ctl+3

; our letters, sixteen to a row
        lea font,a0
        moveq #0,d1
.glyph: moveq #0,d0
        move.w d1,d0
        lsr.w #4,d0
        mulu #1024,d0
        moveq #0,d2
        move.w d1,d2
        and.w #15,d2
        add.l d2,d0
        lea glyphs,a1
        adda.l d0,a1
        moveq #7,d2
.grow:  move.b (a0)+,(a1)
        adda.l #128,a1
        dbra d2,.grow
        addq.w #1,d1
        cmp.w #64,d1
        bne .glyph

        lea t_title,a0
        bsr print
        move.b #$40,mover_ctl+3 ; the title again, its dots turned over
        move.b #$0C,mover
        move.b #199,mover+1
        move.b #0,mover+2
        move.b #7,mover+3
        move.w #300,mover+4
        move.w #10,mover+6
        move.w #10,mover_from
        move.w #10,mover_from+2
        bsr wait
        move.b #0,mover_ctl+3
        bsr newline

; the memory: the last 2K of each 64K through the window, each with its own number
        lea t_memory,a0
        bsr print
        moveq #0,d1
.mark:  move.w d1,d0
        lsl.w #5,d0
        add.w #$401F,d0
        move.w d0,window_page
        move.l d1,window
        addq.w #1,d1
        cmp.w #16,d1
        bne .mark
        moveq #0,d1
        moveq #0,d7
.look:  move.w d1,d0
        lsl.w #5,d0
        add.w #$401F,d0
        move.w d0,window_page
        cmp.l window,d1
        beq .same
        moveq #1,d7
.same:  addq.w #1,d1
        cmp.w #16,d1
        bne .look
        lea t_good,a0
        tst.w d7
        beq .say
        lea t_bad,a0
        bsr print
        lea t_bad2,a0
.say:   bsr print
        bsr newline

; the mapper: a write to a page that may not be written, a read of one that is not there, then a write that may be
        lea t_mapper,a0
        bsr print
        move.b #0,faults
        move.w #$0020,window_page
        lea .after1,a6
        move.b #1,window
.after1: move.w #$C020,window_page
        lea .after2,a6
        tst.b window
.after2: move.w #$4020,window_page
        lea .after3,a6
        move.b #1,window
.after3: move.b faults,d0
        bsr hex2
        move.b cause,d0
        bsr hex2
        bsr newline

; the CIO's port B as the board wires it: the mover at rest, neither DMA source chosen, no floppy interrupt
        lea t_cio,a0
        bsr print
        move.b #1,cio_ctl
        move.b #0,cio_ctl
        move.b cio_b,d0
        bsr hex2
        bsr newline

; the loops in a frame, by the vertical sync
        lea t_timer,a0
        bsr print
.low:   btst #6,mover
        bne .low
.high:  btst #6,mover
        beq .high
        moveq #0,d2
.sync:  addq.l #1,d2
        btst #6,mover
        bne .sync
.frame: addq.l #1,d2
        btst #6,mover
        beq .frame
        move.w d2,d0
        bsr hex4
        bsr newline

; the floppy controller: the machine's own drive, its head to track 0
        lea t_disk,a0
        bsr print
        move.w #$0C1D,latches
        move.b #$D0,fdc
        move.w #1000,d1
.settle: dbra d1,.settle
        move.b #$09,fdc
        move.l #$80000,d1
.busy:  btst #0,fdc
        beq .found
        subq.l #1,d1
        bne .busy
.found: move.b fdc,d0
        bsr hex2
        move.b fdc+2,d0
        bsr hex2
        move.w #$001D,latches
        bsr newline

; the keyboard: the DART's channel B as the real ROM sets it, with an interrupt for each character
        lea t_keys,a0
        bsr print
        move.b #$18,dart_b
        move.b #4,dart_b
        move.b #$44,dart_b
        move.b #3,dart_b
        move.b #$C1,dart_b
        move.b #5,dart_b
        move.b #$EA,dart_b
        move.b #2,dart_b
        move.b #$40,dart_b      ; its vector
        move.b #1,dart_b
        move.b #$18,dart_b
        move.b #0,have
        move.w #$2400,sr
.keys:  tst.b have
        beq .keys
        move.b #0,have
        move.b key,d0
        bsr hex2
        bra .keys

key_in: move.b dart_b+2,key
        move.b #1,have
        move.b #$38,dart_a      ; the interrupt is over
        rte

; A fault of the mapper: counted, and on at the place that A6 names.
bus_error: addq.b #1,faults
        lea 14(sp),sp
        jmp (a6)

newline: move.w #10,cur_x
        add.w #12,cur_y
        movem.l d0/a1,-(sp)
        moveq #10,d0
        movea.l text_at,a1
        move.b d0,(a1)
        addq.l #1,text_at
        movem.l (sp)+,d0/a1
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

; d0 a letter: into the text, and its eight dots by eight from beside the picture to where the next one goes
letter: movem.l d0-d1/a1,-(sp)
        and.w #$7F,d0
        movea.l text_at,a1
        move.b d0,(a1)
        addq.l #1,text_at
        sub.w #32,d0
        move.b #$0C,mover       ; to the right and downwards
        move.b #7,mover+1
        move.b #0,mover+2
        move.b #7,mover+3
        move.w cur_x,mover+4
        move.w cur_y,mover+6
        move.w d0,d1
        and.w #15,d1
        lsl.w #3,d1
        add.w #768,d1
        move.w d1,mover_from
        lsr.w #4,d0
        lsl.w #3,d0
        add.w #32,d0
        move.w d0,mover_from+2  ; and it goes
        bsr wait
        add.w #9,cur_x
        movem.l (sp)+,d0-d1/a1
        rts

wait:   btst #7,mover
        bne wait
        rts

unexpected: move.w #$2700,sr
        lea t_unexpected,a0
        bsr print
        lea t_unexpected2,a0
        bsr print
.stop:  stop #$2700
        bra .stop

; the 6845's first fourteen registers: 31 characters of 32 dots and 67 rows of 16 lines and 3 more in all, 24 by 64
; shown, the address as a row and a column
crtc_values: db $1E,$18,$1A,$82,$42,$03,$40,$40,$04,$0F,$20,$00,$00,$00

t_title: db "VITRINE ABC 1600 TEST",0
t_memory: db "MEMORY 16 BLOCKS ",0
t_good: db "GOOD",0
t_bad:  db "BA",0             ; in two parts, so that the word is only in the memory when it was printed
t_bad2: db "D",0
t_mapper: db "MAPPER ",0
t_cio:  db "CIO ",0
t_timer: db "TIMER ",0
t_disk: db "DISK ",0
t_keys: db "KEYS ",0
t_unexpected: db "UNEXPEC",0
t_unexpected2: db "TED",0
        align 2
font:   font 8
