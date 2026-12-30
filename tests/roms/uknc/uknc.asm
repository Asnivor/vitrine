; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our own ROM for the UKNC: what its peripheral processor runs, from the last window of the ROM. The other three windows
; hold the central processor's program (central.asm). It tests plane 0 by its own addresses and the rest of the planes by
; the registers for them, builds the list of the picture's lines with palettes, shades, scales and a cursor in it, tries
; the dots' registers, its timer and the frame's interrupt, loads and starts the central processor, writes what that says,
; tries the channels, plays the five tones and shows the keyboard's codes.

        cpu pdp11
        org $E000

VARS    equ $0400
PLACE   equ VARS+0              ; the next letter's plane address
LINE    equ VARS+2              ; its line's
COPY    equ VARS+4              ; where the next letter's code goes, for whoever reads the memory
ERRORS  equ VARS+6
FRAMES  equ VARS+8
KEYS    equ VARS+10
HIGH    equ VARS+12             ; what was wrong in plane 0 from $8000, and in planes 1 and 2
OTHERS  equ VARS+14
TEXT    equ $0800
MOVED   equ $1000               ; a routine that runs from RAM
LIST    equ $2000               ; the picture's lines, 8 bytes each
FIRST   equ $00B8               ; where the display begins to read

PICTURE equ $8000               ; 240 lines of 80 bytes
EMPTY   equ $D000

ADDRESS equ $FE08               ; the planes by registers
PLANE0  equ $FE0A
PLANES  equ $FE0C
PEN     equ $FE0E
PAPERLO equ $FE10
PAPERHI equ $FE12
DOTS    equ $FE14
MASK    equ $FE16
MAP     equ $FE2C
FROM    equ $FE30               ; the channels: data in, status, data out, status
FROMST  equ $FE36
TO      equ $FE38
TOST    equ $FE3E
DISK    equ $FE58
KEYST   equ $FFC0
KEYDATA equ $FFC2
TIMER   equ $FFC8
RELOAD  equ $FFCA
SYSTEM  equ $FFCE

NORMAL  equ $0301               ; ROM in every window, and neither processor's event
MINE    equ $0201               ; and with this one's
BOTH    equ $0001
ALLRAM  equ $03F0

        dw begin,$00E0
        dw halted,$00E0
        ds $E078-$,0
        dw halted,$00E0,halted,$00E0
halted: br halted

begin:  mov #NORMAL,@#MAP
        clr @#SYSTEM
        clr r1
        mov #$8000,r2
        mov #.tested,r5
        jmp ram
.tested:
        mov #$0200,sp
        mov r0,r4
        clr r1
.vector: mov #error,(r1)+
        mov #$80,(r1)+
        cmp r1,#$B8
        bne .vector
        mov #event,@#$40
        mov #TEXT,@#COPY

        mov r4,-(sp)            ; the RAM behind the ROM, from RAM
        mov #upper,r1
        mov #MOVED,r2
.copy:  mov (r1)+,(r2)+
        cmp r1,#upper_end
        bne .copy
        jsr pc,@#MOVED
        mov r0,@#HIGH
        jsr pc,planes
        mov r0,@#OTHERS
        jsr pc,build

        mov #PICTURE,@#PLACE
        mov #PICTURE,@#LINE
        jsr r5,say
        db "VITRINE TESTS THE UKNC",10,"PLANE 0 TO 8000 ",0
        align 2
        mov (sp)+,r0
        jsr pc,verdict
        jsr r5,say
        db " TO FE00 ",0
        align 2
        mov @#HIGH,r0
        jsr pc,verdict
        jsr r5,say
        db 10,"PLANES 1 AND 2 FROM 7000 ",0
        align 2
        mov @#OTHERS,r0
        jsr pc,verdict
        jsr r5,say
        db 10,"DOTS ",0
        align 2
        jsr pc,dots
        jsr pc,verdict

        jsr r5,say
        db 10,"ROM ",0
        align 2
        mov #$8000,r1           ; the first three windows hold the same
        clr r0
.rom:   cmp (r1),$2000(r1)
        beq .same
        inc r0
.same:  cmp (r1),$4000(r1)
        beq .on
        inc r0
.on:    tst (r1)+
        cmp r1,#$A000
        bne .rom
        jsr pc,verdict
        jsr r5,say
        db " CARTRIDGE ",0
        align 2
        clr @#ERRORS
        mov #NORMAL-1,@#MAP     ; no bank of a cartridge: nothing answers
        tst @#$8000
        mov #NORMAL,@#MAP
        tst @#ERRORS
        bne .none
        jsr r5,say
        db "FAULT",0
        align 2
        br .timer
.none:  jsr r5,say
        db "NONE",0
        align 2

.timer: jsr r5,say
        db 10,"LOOPS IN 2 MS ",0
        align 2
        mov #1000,@#RELOAD
        mov #1,@#TIMER
        clr r0
.loop:  inc r0
        bit #$80,@#TIMER
        beq .loop
        clr @#TIMER
        tst @#$FFCC             ; reading the count clears the flag
        jsr pc,number
        jsr r5,say
        db " IN A FRAME ",0
        align 2
        mov #MINE,@#MAP
        clr @#FRAMES
        clr r0
        mtps #0
.first: tst @#FRAMES
        beq .first
.count: inc r0
        cmp @#FRAMES,#1
        beq .count
        mov #NORMAL,@#MAP
        jsr pc,number
        jsr r5,say
        db 10,"DISKS ",0
        align 2
        mov #$10,@#DISK         ; a drive's motor
        mov @#DISK,r0
        jsr pc,hex
        clr @#DISK
        jsr pc,newline

        jsr pc,central
        jsr pc,channels
        jsr pc,sounds
        jmp keyboard

; ---- the memory ----
upper:  mov #ALLRAM,@#MAP
        mov #$8000,r1
        mov #$FE00,r2
        mov #upper_back-upper+MOVED,r5
        br upper_ram
upper_back:
        mov #NORMAL,@#MAP
        rts pc
upper_ram:
        include "../common/ram_pdp11.asm"
upper_end:

; Planes 1 and 2 from $7000, a word at a time, and plane 0's last bytes with them.
planes: mov #ADDRESS,r1
        mov #PLANES,r2
        mov #$7000,r3
        clr r0
.fill:  mov r3,(r1)
        mov r3,(r2)
        inc r3
        bne .fill
        mov #$7000,r3
.check: mov r3,(r1)
        mov (r2),r4
        sub r3,r4
        bis r4,r0
        mov r3,r4
        com r4
        mov r4,(r2)
        inc r3
        bne .check
        mov #$7000,r3
.last:  mov r3,(r1)
        mov (r2),r4
        com r4
        sub r3,r4
        bis r4,r0
        clr (r2)
        inc r3
        bne .last
        mov #$FE00,r3
.end:   mov r3,(r1)
        clrb @#PLANE0
        inc r3
        bne .end
        tst r0
        rts pc

; Eight dots at once: the pen's colour where a bit is set and the paper's where not, but in the planes of the mask.
dots:   clr r0
        mov #EMPTY-16,@#ADDRESS
        clr @#MASK
        mov #$3333,@#PAPERLO
        mov #$6666,@#PAPERHI
        mov #5,@#PEN
        mov #$0F,@#DOTS
        tst @#DOTS              ; reading it fetches the paper
        cmp @#PAPERLO,#$5555
        beq .one
        inc r0
.one:   cmp @#PAPERHI,#$6666
        beq .two
        inc r0
.two:   mov #2,@#MASK
        clr @#PAPERLO
        clr @#PAPERHI
        clr @#PEN
        mov #$FF,@#DOTS
        tst @#DOTS
        cmp @#PAPERHI,#$2222
        beq .three
        inc r0
.three: tst @#PAPERLO
        beq .four
        inc r0
.four:  clr @#MASK
        clr @#PAPERLO
        clr @#PAPERHI
        clr @#DOTS
        mov #7,@#PEN
        rts pc

; ---- the list of lines ----
; Every line has a palette or a scale before its address: two words, the address, and the next line's place with 2 (there are
; two words) and 4 (they are a palette) and 1 (the cursor goes on or off).
build:  mov #EMPTY,@#FIRST
        mov #LIST+6,@#FIRST+2
        mov #LIST,r1
        mov #307,r2
.fill:  mov #$BA90,(r1)+
        mov #$FEDC,(r1)+
        mov #EMPTY,(r1)+
        mov r1,r0
        add #8,r0
        mov r0,(r1)+
        dec r2
        bne .fill
        mov #PICTURE,r0
        mov #LIST+43*8+4,r1
        mov #240,r2
.picture: mov r0,(r1)
        add #8,r1
        add #80,r0
        dec r2
        bne .picture

        mov #LIST+223*8,r1      ; the last sixty lines
        mov #.lines,r2
.group: mov (r2)+,r3
        beq .bars
        mov 6(r2),r4            ; an address of their own
.line:  bic #7,-2(r1)
        bis 4(r2),-2(r1)
        mov (r2),(r1)+
        mov 2(r2),(r1)+
        tst r4
        beq .own
        mov r4,(r1)
        add #80,r4
.own:   add #4,r1
        dec r3
        bne .line
        add #8,r2
        br .group
.bars:  clr @#PAPERLO           ; eight colours, for 48 lines
        clr @#PAPERHI
        clr @#MASK
        mov #PICTURE+180*80,r1
        mov #48,r2
.bar:   clr r3
.colour: mov r3,@#PEN
        mov #10,r4
.byte:  mov r1,@#ADDRESS
        mov #$FF,@#DOTS
        inc r1
        dec r4
        bne .byte
        inc r3
        cmp r3,#8
        bne .colour
        dec r2
        bne .bar
        mov #7,@#PEN
        rts pc
.lines: dw 4,$3210,$7654,6,0    ; how many, the two words, the bits, the address
        dw 4,$BA98,$FEDC,6,0
        dw 4,$4567,$0123,6,0
        dw 4,$CDEF,$89AB,6,0
        dw 4,$8421,$FBDE,6,0
        dw 4,$F7F7,$0808,6,0
        dw 4,$9911,$CC44,6,0
        dw 4,$BA90,$FEDC,6,0
        dw 2,$0009,$0000,2,0    ; the shades
        dw 2,$0009,$0001,2,0
        dw 2,$0009,$0002,2,0
        dw 2,$0009,$0003,2,0
        dw 2,$0009,$0004,2,0
        dw 2,$0009,$0005,2,0
        dw 2,$0009,$0006,2,0
        dw 2,$0009,$0007,2,0
        dw 8,$200C,$0017,3,PICTURE      ; the title, two, four and eight dots wide, and the cursor
        dw 2,$2071,$0027,3,PICTURE
        dw 2,$200A,$0037,3,PICTURE
        dw 0

; ---- the central processor ----
central:
        mov #$C000,r1
        mov #$7000,r2
.load:  mov r2,@#ADDRESS
        mov (r1)+,@#PLANES
        inc r2
        cmp r1,#$C800
        bne .load
        mov #BOTH,@#MAP
        mov #$8000,@#SYSTEM
        clr r2
        mov @#FRAMES,r3
        add #200,r3
.wait:  bit #8,@#FROMST
        bne .byte
        cmp @#FRAMES,r3
        bmi .wait
        jsr r5,say
        db "NO ANSWER",10,0
        align 2
        rts pc
.byte:  movb @#FROM,r0
        beq .end
        jsr pc,putc
        br .wait
.end:   rts pc

; A byte there on the second channel, and what comes back on that one and on the third.
channels:
        jsr r5,say
        db "CHANNELS ",0
        align 2
        clr r1
        clr r2
.next:  bit #$10,@#TOST
        beq .next
        movb r1,@#TO+2
        clr r3
.wait:  inc r3
        beq .late
        mov @#FROMST,r0
        bic #$FFCF,r0
        cmp r0,#$30
        bne .wait
        mov r1,r0
        inc r0
        cmpb r0,@#FROM+2
        beq .one
        inc r2
.one:   cmpb r0,@#FROM+4
        beq .two
        inc r2
.two:   inc r1
        cmp r1,#200
        bne .next
        br .end
.late:  inc r2
.end:   mov r2,r0
        jsr pc,verdict
        jmp newline

; ---- the sounds ----
; Each of the five bits lets one of the timer's in, and then all of them.
sounds: mov #$0FFF,@#RELOAD
        mov #1,@#TIMER
        mov #.tones,r1
.next:  mov (r1)+,r0
        beq .end
        bis #$8000,r0
        mov r0,@#SYSTEM
        mov @#FRAMES,r2
        add #8,r2
.wait:  cmp @#FRAMES,r2
        bne .wait
        br .next
.end:   mov #$8000,@#SYSTEM
        clr @#TIMER
        rts pc
.tones: dw $1080,$0880,$0480,$0280,$0180,$0C80,$1880,0

; ---- the keyboard ----
keyboard:
        jsr r5,say
        db "DONE",0
        align 2
        mov #pressed,@#$C0
        mov #$80,@#$C2
        clr @#KEYS
        mov #$40,@#KEYST
        mov #PICTURE+160*80,r4
        clr r1
.show:  mov r4,@#LINE
        mov r4,@#PLACE
        mov #TEXT+$400,@#COPY
        jsr r5,say
        db "KEYS ",0
        align 2
        mov @#KEYS,r1
        mov r1,r0
        jsr pc,hexb
        jsr r5,say
        db " CODES ",0
        align 2
        mov #KEYS+2,r2
.code:  movb (r2)+,r0
        jsr pc,hexb
        jsr pc,space
        cmp r2,#KEYS+18
        bne .code
.wait:  cmp r1,@#KEYS
        beq .wait
        br .show
pressed: mov r0,-(sp)
        mov r1,-(sp)
        mov #KEYS+17,r1         ; the last sixteen, the newest first
.move:  movb -1(r1),(r1)
        dec r1
        cmp r1,#KEYS+2
        bne .move
        movb @#KEYDATA,(r1)
        inc @#KEYS
        mov (sp)+,r1
        mov (sp)+,r0
        rti

error:  inc @#ERRORS
        rti
event:  inc @#FRAMES
        rti

; ---- the letters ----
space:  mov #' ',r0
        br putc
newline: mov #10,r0
putc:   cmp r0,#10
        bne .draw
        add #800,@#LINE
        mov @#LINE,@#PLACE
        rts pc
.draw:  movb r0,@COPY
        inc @#COPY
        mov r1,-(sp)
        mov r2,-(sp)
        sub #32,r0
        asl r0
        asl r0
        asl r0
        add #letters,r0
        mov @#PLACE,r1
        inc @#PLACE
        mov #8,r2
.row:   mov r1,@#ADDRESS
        movb (r0)+,@#DOTS
        add #80,r1
        dec r2
        bne .row
        mov (sp)+,r2
        mov (sp)+,r1
        rts pc
letters: font 8, mirror
        include "../common/say_pdp11.asm"
