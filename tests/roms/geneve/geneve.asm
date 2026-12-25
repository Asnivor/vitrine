; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Myarc Geneve 9640 and the GenMod: 16K in the place of the boot ROM, whose second half
; also stands for the disk card's ROM. It tests the mapper and the memory, counts the loops of a frame in each kind of
; memory, tries the timers, the clock, the GROM simulator, the disk card and the sound, shows the 256 colours, and then
; shows the keyboard's codes, the joysticks and the mouse.
        cpu tms9900
CELLS   equ 0
VDATA   equ $F100               ; the devices, where the Geneve's own programs have them
VCTRL   equ $F102
VINDIR  equ $F106
MAPPER  equ $F110
KEYCODE equ $F118
SOUND   equ $F120
CLOCK   equ $F130
FLAGS   equ $1EE0               ; the processor's flags on the serial bus: 8 keyboard clock, 9 its register,
                                ; 10 native, 11 only the ROM, 15 no extra waits
DISK    equ $1100

WS      equ $F000               ; in the processor's own memory
WSINT   equ $F020
WSDEC   equ $F040
FRAMES  equ $F060
TICKS   equ $F062
KEYPOS  equ $F066
MOUSEX  equ $F068
MOUSEY  equ $F06A
LOOP    equ $F070               ; a copy of the counting loop
STACK   equ $F0F0

WINDOW  equ $A000               ; whichever page is being looked at
WINMAP  equ $F115

        org 0
        dwbe WS, start
        dwbe WSINT, frame       ; the TMS9901's
        dwbe WSINT, start
        dwbe WSDEC, tick        ; the decrementer's
        dwbe WSINT, start

frame:  movb @VCTRL,r0
        inc @FRAMES
        rtwp
tick:   inc @TICKS
        rtwp

pages:  db $F0,$EC,$00,$01,$02,$03,$F1,$04
registers: ; the video chip's, from 0 on: 80 columns, the cells at 0, the letters at 1000h, the marks at 0A00h
        db $04,$70,$03,$2F,$02,$00,$00,$F4,$0A,$00,$00,$00,$4F,$00,$00,$00
registers_end:

start:  limi 0
        li r10,STACK
        li r12,FLAGS
        sbo 10
        sbo 15
        li r1,pages
        li r2,MAPPER
        li r3,8
.map:   movb *r1+,*r2+
        dec r3
        jne .map
        sbz 11
        clr @FRAMES
        clr @TICKS
        clr @KEYPOS
        clr @MOUSEX
        clr @MOUSEY

        bl @textmode
        li r1,0
        bl @seek
        li r3,2560
        li r0,$2000
.blank: movb r0,@VDATA
        dec r3
        jne .blank
        li r1,$0A00             ; no marks
        bl @seek
        li r3,256
        clr r0
.marks: movb r0,@VDATA
        dec r3
        jne .marks
        li r1,$1100
        bl @seek
        li r1,letters
        li r3,512
.font:  movb *r1+,@VDATA
        dec r3
        jne .font

        li r1,t_title
        bl @lineat
        clr r12
        sbz 0
        sbo 2                   ; the TMS9901 lets the video chip's interrupt through
        limi 1

; ---- which pages are there: each gets its number, from the last down ----
        li r1,t_pages
        bl @lineat
        li r3,$EF00
.mark:  movb r3,@WINMAP
        mov r3,@WINDOW
        ai r3,$FF00
        joc .mark
        clr r3
        clr r4
.look:  movb r3,@WINMAP
        c @WINDOW,r3
        jne .absent
        inc r4
.absent: ai r3,$0100
        ci r3,$F000
        jne .look
        mov r4,r0
        sla r0,3
        bl @decimal
        li r1,t_k
        bl @print

; ---- the main memory and the fast one ----
        li r1,t_main
        bl @lineat
        clr r3
        li r4,$4000
        bl @memory
        li r1,t_fast
        bl @lineat
        li r3,$EC00
        li r4,$F000
        bl @memory
        li r1,t_second
        bl @lineat
        li r3,$E800
        movb r3,@WINMAP
        li r0,$5AA5
        mov r0,@WINDOW
        c @WINDOW,r0
        jeq .second
        li r1,t_none
        bl @print
        jmp .speeds
.second: li r4,$EC00
        bl @memory

; ---- how many loops a frame has, with the loop in each kind of memory ----
.speeds: li r1,t_speeds
        bl @lineat
        bl @count
        bl @shown
        li r2,LOOP
        bl @elsewhere
        li r2,$2000             ; the fast memory
        bl @elsewhere
        li r2,$4000             ; the main memory
        bl @elsewhere
        li r12,FLAGS
        sbz 15                  ; the same with another wait state
        li r2,$4000
        bl @elsewhere
        li r12,FLAGS
        sbo 15

; ---- the timers over a frame, and the decrementer's interrupt ----
        li r1,t_timers
        bl @lineat
        bl @nextframe
        seto r0
        mov r0,@$FFFA
        li r12,FLAGS
        sbz 0
        sbo 1
        bl @nextframe
        mov @$FFFA,r0
        neg r0
        dec r0
        bl @hexspace
        li r0,750               ; a thousand times a second
        mov r0,@$FFFA
        sbz 1
        sbo 1
        clr @TICKS
        limi 3
        bl @nextframe
        clr @TICKS
        bl @nextframe
        mov @TICKS,r3
        limi 1
        li r12,FLAGS
        sbz 1
        mov r3,r0
        bl @hexspace
        bl @nextframe
        clr r12
        sbo 0                   ; the TMS9901's own
        li r12,2
        li r1,$3FFF
        ldcr r1,14
        clr r12
        sbz 0
        bl @nextframe
        clr r12
        sbo 0
        li r12,2
        clr r2
        stcr r2,14
        clr r12
        sbz 0
        li r0,$3FFF
        s r2,r0
        bl @hexword

; ---- the clock, from the years down ----
        li r1,t_clock
        bl @lineat
        li r4,CLOCK+13
        li r5,marks
.digit: movb *r4,r0
        andi r0,$0F00
        ai r0,$3000
        movb r0,@VDATA
        movb *r5+,r0
        jeq .next
        movb r0,@VDATA
.next:  dec r4
        ci r4,CLOCK+1
        jne .digit

; ---- the TI-99/4A's view: the GROM simulator at 9800h, from the page 38h ----
        li r1,t_grom
        bl @lineat
        li r0,$3800
        movb r0,@WINMAP
        li r4,WINDOW
        li r0,$0102
.fill:  mov r0,*r4+
        ai r0,$0303
        ci r4,WINDOW+$2000
        jne .fill
        li r0,$0300             ; or the GROMs aren't there
        movb r0,@MAPPER+6
        li r12,FLAGS
        limi 0
        sbz 10
        li r1,$1234
        movb r1,@$9C02
        swpb r1
        movb r1,@$9C02
        movb @$9800,r3
        swpb r3
        movb @$9800,r3
        movb @$9802,r4
        swpb r4
        movb @$9802,r4
        sbo 10
        limi 1
        li r0,$F100
        movb r0,@MAPPER+6
        mov r3,r0
        bl @hexspace
        mov r4,r0
        bl @hexword

; ---- the disk card: its ROM, its memory and its controller's registers ----
        li r1,t_disk
        bl @lineat
        li r0,$BA00
        movb r0,@WINMAP
        li r12,DISK
        sbo 0
        li r0,$5AC3
        mov r0,@WINDOW+$1000    ; only this card has memory there
        c @WINDOW+$1000,r0
        jeq .card
        li r1,t_other
        bl @print
        jmp .nocard
.card:  sbo 1                   ; the controller out of its reset
        clr r5
        c @WINDOW,@$C000        ; the same bytes stand for its ROM
        jeq .cardrom
        inc r5
.cardrom: movb r0,@WINDOW+$1F03 ; the track
        movb @WINDOW+$1F03,r1
        cb r1,r0
        jeq .track
        inc r5
.track: bl @verdict
        li r12,DISK
.nocard: sbz 1
        sbz 0

; ---- the sound chip: its three tones and the noise ----
        li r1,t_sound
        bl @lineat
        li r4,tones
.tone:  movb *r4+,r0
        jeq .silent
        movb r0,@SOUND
        movb *r4+,r0
        movb r0,@SOUND
        movb *r4+,r0
        movb r0,@SOUND
        movb *r4+,r5
        li r3,10
        bl @wait
        movb r5,@SOUND
        jmp .tone
.silent: li r5,0
        bl @verdict

        bl @colours
        b @keys

tones:  db $8E,$0F,$90,$9F, $A0,$14,$B2,$BF, $C0,$0A,$D4,$DF, $E5,$E5,$F0,$FF, 0
marks:  db 0,"-",0,"-",0," ",0,":",0,":",0,0
t_title:  dwbe 0
        db "VITRINE TEST ROM - GENEVE 9640",0
        align 2
t_pages: dwbe 160
        db "PAGES OF MEMORY   ",0
        align 2
t_main: dwbe 240
        db "MAIN MEMORY       ",0
        align 2
t_fast: dwbe 320
        db "FAST MEMORY       ",0
        align 2
t_second: dwbe 400
        db "SECOND FAST CHIP  ",0
        align 2
t_speeds: dwbe 480
        db "LOOPS IN A FRAME  ",0
        align 2
t_timers: dwbe 560
        db "TIMERS            ",0
        align 2
t_clock: dwbe 640
        db "CLOCK             ",0
        align 2
t_grom: dwbe 720
        db "GROM SIMULATOR    ",0
        align 2
t_disk: dwbe 800
        db "DISK CARD         ",0
        align 2
t_sound: dwbe 880
        db "SOUND             ",0
        align 2
t_keys: dwbe 1040
        db "KEYS",0
        align 2
t_sticks: dwbe 1440
        db "JOYSTICKS AND MOUSE  ",0
t_none: db "NONE",0
t_other: db "NOT MYARC S",0
t_k:    db "K",0
        align 2

; ---- 80 columns of letters ----
textmode:
        li r1,registers
        li r2,$8000
.set:   movb *r1+,@VCTRL
        movb r2,@VCTRL
        ai r2,$0100
        ci r2,$8000+(registers_end-registers)*256
        jne .set
        rt
; the video memory's address R1, within its first 16K, for writing
seek:   ori r1,$4000
        swpb r1
        movb r1,@VCTRL
        swpb r1
        movb r1,@VCTRL
        rt
; R0 in decimal, four digits; uses R1, R2 and R6
decimal: li r2,1000
.digit: clr r1
        mov r0,r6
        mov r6,r7
        clr r6
        div r2,r6
        mov r7,r0
        ai r6,$0030
        swpb r6
        movb r6,@VDATA
        mov r2,r7
        clr r6
        div @ten,r6
        mov r6,r2
        jne .digit
        rt
ten:    dwbe 10
        include "../common/text9900.asm"

nextframe: li r3,1
; R3 frames
wait:   a @FRAMES,r3
.wait:  c @FRAMES,r3
        jne .wait
        rt

; ---- the pages from R3's high byte up to R4's: all are filled before any is read ----
memory: mov r11,r9
        clr r5
        mov r3,r8
.page:  movb r3,@WINMAP
        mov r3,r0
        ai r0,$A5C3
        li r1,WINDOW
        li r2,$1D35
.fill:  mov r0,*r1+
        a r2,r0
        mov r0,*r1+
        a r2,r0
        ci r1,WINDOW+$2000
        jne .fill
        ai r3,$0100
        c r3,r4
        jne .page
        mov r8,r3
.check: movb r3,@WINMAP
        mov r3,r0
        ai r0,$A5C3
        li r1,WINDOW
.word:  c *r1,r0
        jeq .right
        inc r5
.right: inv r0
        mov r0,*r1
        c *r1+,r0
        jeq .right2
        inc r5
.right2: inv r0
        a r2,r0
        ci r1,WINDOW+$2000
        jne .word
        ai r3,$0100
        c r3,r4
        jne .check
        mov r9,r11
        b @verdict

; ---- the counting loop, which can run anywhere: R3 is how many turns a frame has ----
count:  mov @FRAMES,r0
.start: c @FRAMES,r0
        jeq .start
        mov @FRAMES,r0
        clr r3
.loop:  inc r3
        c @FRAMES,r0
        jeq .loop
        rt
count_end:
; the same from R2
elsewhere: dect r10
        mov r11,*r10
        li r0,count
        mov r2,r4
.copy:  mov *r0+,*r2+
        ci r0,count_end
        jne .copy
        bl *r4
        mov *r10+,r11
shown:  mov r3,r0
        b @hexspace

; ---- 256 colours, drawn by the video chip itself on its second 64K ----
colours: dect r10
        mov r11,*r10
        li r1,graphics
        li r2,(graphics_end-graphics)/2
        bl @several
        clr r4                  ; the colour
.box:   mov r4,r0
        andi r0,$0F00
        sla r0,4
        mov r0,@LOOP            ; from the left, 16 to a row
        mov r4,r0
        andi r0,$F000
        srl r0,12
        mpy @thirteen,r0
        swpb r1
        mov r1,@LOOP+2
        bl @ready
        limi 0
        li r0,$2400             ; the registers from 36 on, one after the other
        movb r0,@VCTRL
        li r0,$9100
        movb r0,@VCTRL
        movb @LOOP,@VINDIR      ; the left
        movb @zero,@VINDIR
        movb @LOOP+2,@VINDIR    ; the top, on the page 1
        movb @one,@VINDIR
        li r1,.size
        li r2,4
.next:  movb *r1+,@VINDIR
        dec r2
        jne .next
        movb r4,@VINDIR
        movb @zero,@VINDIR
        movb @fill,@VINDIR
        limi 1
        ai r4,$0100
        jne .box
        bl @ready
        li r1,diagonal
        li r2,(diagonal_end-diagonal)/2
        bl @several
        li r3,40
        bl @wait
        bl @textmode
        mov *r10+,r11
        rt
.size:  db 16,0,13,0
thirteen: dwbe 13
zero:   db 0
one:    db 1
fill:   db $C0
        align 2
graphics: db $0E,$80,$60,$81,$3F,$82,$0A,$88,$80,$89,$00,$87
graphics_end:
diagonal: ; a line that turns what is under it round
        db 0,$80+36,0,$80+37,0,$80+38,1,$80+39,255,$80+40,0,$80+41,200,$80+42,0,$80+43,$FF,$80+44,0,$80+45,$73,$80+46
diagonal_end:
; R2 pairs of a value and a register, at R1
several: limi 0
.next:  movb *r1+,@VCTRL
        movb *r1+,@VCTRL
        dec r2
        jne .next
        limi 1
        rt
; until the video chip has done its command
ready:  mov r11,r9
.again: li r0,$0200
        bl @status
        srl r0,9
        joc .again
        mov r9,r11
        rt
; R0's high byte: a status register's number, then what is in it
status: limi 0
        movb r0,@VCTRL
        li r0,$8F00
        movb r0,@VCTRL
        clr r0
        movb @VCTRL,r0
        movb @zero,@VCTRL
        swpb r0
        ori r0,$8F00
        movb r0,@VCTRL
        swpb r0
        andi r0,$FF00
        limi 1
        rt

; ---- what is pressed and moved, for ever ----
keys:   li r1,t_keys
        bl @lineat
        li r1,$8A88             ; the video chip's port is a mouse's
        limi 0
        movb r1,@VCTRL
        swpb r1
        movb r1,@VCTRL
        limi 1
        li r12,FLAGS
        sbo 8
        sbo 9
.again: clr r12
        tb 8
        jeq .none
        movb @KEYCODE,r8
        li r12,FLAGS
        sbz 9
        sbo 9
        mov @KEYPOS,r1
        ai r1,1120
        bl @seek
        mov @KEYPOS,r1
        ai r1,3
        ci r1,240
        jne .place
        clr r1
.place: mov r1,@KEYPOS
        mov r8,r0
        bl @hexbyte
.none:  bl @nextframe
        li r1,t_sticks
        bl @lineat
        clr r12
        sbo 18                  ; the first joystick
        bl @stick
        clr r12
        sbz 18
        bl @stick
        li r0,$0300
        bl @status
        sra r0,8
        a r0,@MOUSEX
        li r0,$0500
        bl @status
        sra r0,8
        a r0,@MOUSEY
        mov @MOUSEX,r0
        bl @hexspace
        mov @MOUSEY,r0
        bl @hexspace
        li r0,$0100
        bl @status
        andi r0,$C000
        clr r12
        tb 10
        jeq .up
        ori r0,$2000
.up:    mov r0,r8
        bl @hexbyte
        b @.again
stick:  mov r11,r9
        clr r0
        li r12,6
        stcr r0,5
        inv r0
        andi r0,$1F00
        bl @hexbyte
        mov r9,r11
        b @space

        ds $2000-$,$FF
; ---- the second half: at C000h, and the disk card's ROM ----
        dwbe $AA01
letters equ $C002
        font 8
        ds $4000-$,$FF
