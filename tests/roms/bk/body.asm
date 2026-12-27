; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; What the ROMs of the BK-0010 and the BK-0011M do. It tests the memory with registers alone, says which sockets and pages
; hold what, tries the traps, counts the processor's loops by its own timer, and the frame's interrupt where there is one,
; goes through the scroll register, the pages and palettes of the picture, plays the speaker, the AY and the Covox, and then
; shows the keyboard's codes and the joystick. Letters are eight points of four colours wide, so 32 to a line.

BUSERR  equ $0004               ; the vectors
KEYVEC  equ $0030
FRAMEV  equ $0040
ALTVEC  equ $00BC

VARS    equ $0200               ; the stack is below
PLACE   equ VARS+0              ; where the next letter goes
LINE    equ VARS+2              ; the start of its line
PAPER   equ VARS+4              ; the bits a letter doesn't have
ERRORS  equ VARS+6              ; bus errors seen
FRAMES  equ VARS+8
CODE    equ VARS+10             ; the last key's code, and its vector
VECTOR  equ VARS+12
KEYS    equ VARS+14             ; how many there were
WAS     equ VARS+16             ; what is on the screen of KEYS and the ports
FAULTS  equ VARS+24
COPY    equ VARS+26             ; where the next letter's code goes, for whoever reads the memory
LOWEST  equ VARS+28             ; what was wrong with the memory tested first
FOUND   equ VARS+$30            ; a letter for each page
FAST    equ VARS+$40            ; the loop's copy in RAM
TEXT    equ $0400

SCREEN  equ $4000
DISK    equ $FE58
KEYST   equ $FFB0
KEYDATA equ $FFB2               ; the BK-0011M's palette, when written
SCROLL  equ $FFB4
LIMIT   equ $FFC6               ; the processor's timer
COUNTER equ $FFC8
CONTROL equ $FFCA
PORT    equ $FFCC
SYSTEM  equ $FFCE
PAGES   equ $1800               ; page 5, the picture's, at $4000 of the BK-0011M

start:  mov #$02D8,@#SCROLL
        mov #$40,@#KEYST
        mov #PAGES,r0
        mov #BIG,r1
        beq .small
        mov r0,@#SYSTEM
        mov #$4000,@#KEYDATA    ; the first palette, and no interrupts
        clr r1
        mov #SCREEN,r2
        br .test
.small: clr r1
        mov #$8000,r2
.test:  mov #.tested,r5
        jmp ram
.tested:
        mov #VARS,sp
        mov r0,@#LOWEST
        clr @#FAULTS
        mov #TEXT,@#COPY

        clr r1                  ; every vector first leads to an error's
.vector: mov #error,(r1)+
        mov #$80,(r1)+
        cmp r1,#$C0
        bne .vector
        mov #BIG,r0
        beq .title
        mov r2,-(sp)
        jsr pc,pages
        mov (sp)+,r2
.title: jsr pc,clear
        mov #$5555,@#PAPER      ; red
        jsr r5,at
        dw 0
        jsr r5,say
        db "VITRINE TESTS THE BK-00",0
        align 2
        mov #BIG,r0
        beq .ten
        jsr r5,say
        db "11M",0
        align 2
        br .named
.ten:   jsr r5,say
        db "10",0
        align 2
.named: clr @#PAPER
        jsr r5,at
        dw 2
        jsr r5,say
        db "RAM 0000 TO ",0
        align 2
        mov r2,r0
        jsr pc,hex
        jsr pc,space
        mov @#LOWEST,r0
        jsr pc,verdict
        jsr pc,newline
        mov #BIG,r0
        beq sockets
        jsr pc,roms
        br checks

; ---- the BK-0010's sockets: $A000, $C000 and $E000 ----
sockets:
        mov #$A000,r1
.next:  mov r1,r0
        jsr pc,hex
        jsr pc,space
        clr @#ERRORS
        mov (r1),r0
        tst @#ERRORS
        bne .none
        mov r0,(r1)
        tst @#ERRORS
        beq .ram
        mov #$2000,r3           ; the last has $80 less, and beside the disks' $1000 less
        cmp r1,#$E000
        bne .compare
        mov #$1000,r3
.compare:
        mov #$8000,r2
        jsr pc,same
        jsr r5,say
        db "ROM ",0
        align 2
        jsr pc,verdict
        br .done
.ram:   mov r1,r2
        add #$2000,r2
        mov r1,-(sp)
        mov #.back,r5
        jmp ram
.back:  mov r0,r2
        jsr r5,say
        db "RAM ",0
        align 2
        mov r2,r0
        jsr pc,verdict
        mov (sp)+,r1
        br .done
.none:  jsr r5,say
        db "NOTHING",0
        align 2
.done:  jsr pc,newline
        add #$2000,r1
        bne .next

checks: jsr pc,traps
        jsr pc,speed
        jsr pc,disks
        jsr pc,colours
        jsr pc,scrolls
        mov #BIG,r0
        beq .sound
        jsr pc,palettes
.sound: jsr pc,sounds
        jmp keyboard

; r3 bytes at r1 against those at r2: r0 is nought if they are the same. r1 is kept.
same:   mov r1,-(sp)
        clr r0
.word:  cmp (r1)+,(r2)+
        beq .right
        inc r0
.right: sub #2,r3
        bne .word
        mov (sp)+,r1
        rts pc

; ---- the BK-0011M's pages ----
; Each through the window at $4000, by its code; then a mark in each shows that no two are one, and that the window at
; $8000 shows the same ones. Code 6 is the page at 0, which holds the stack.
pages:  clr r2
.page:  cmp r2,#6
        beq .own
        mov #SCREEN,r1
        mov r2,-(sp)
        jsr pc,select
        mov #$8000,r2
        mov #.back,r5
        jmp ram
.back:  mov (sp)+,r2
        mov #SCREEN,r1
        mov r2,(r1)
        tst r0
        bne .bad
        mov #'0',r0
        add r2,r0
        br .show
.own:   mov #'-',r0
        br .show
.bad:   mov #'!',r0
.show:  movb r0,FOUND(r2)
        inc r2
        cmp r2,#8
        bne .page
        clr r2                  ; the marks
        clr r3
.check: cmp r2,#6
        beq .skip
        jsr pc,select
        cmp (r1),r2
        beq .first
        inc r3
.first: cmp $4000(r1),r2
        beq .skip
        inc r3
.skip:  inc r2
        cmp r2,#8
        bne .check
        jsr pc,home
        mov r3,@#FAULTS
        rts pc

; What `pages` found, and the ROMs that the window at $8000 can have.
roms:   jsr r5,say
        db "PAGES ",0
        align 2
        clr r2
.page:  movb FOUND(r2),r0
        jsr pc,putc
        inc r2
        cmp r2,#8
        bne .page
        jsr pc,space
        mov @#FAULTS,r0
        jsr pc,verdict
        jsr pc,newline
        mov #1,r2               ; the ROMs that the window at $8000 can have
.rom:   mov #PAGES,r0
        bis r2,r0
        mov r0,@#SYSTEM
        jsr r5,say
        db "ROM ",0
        align 2
        mov r2,r0
        jsr pc,hexb
        jsr pc,space
        clr @#ERRORS
        tst @#$8000
        tst @#ERRORS
        bne .none
        mov r2,-(sp)
        mov #$8000,r1
        mov #$C000,r2
        mov #$2000,r3
        jsr pc,same
        mov r0,-(sp)
        mov #$A000,r1
        mov #$C000,r2
        mov #$2000,r3
        jsr pc,same
        add (sp)+,r0
        jsr pc,verdict
        mov (sp)+,r2
        br .after
.none:  jsr r5,say
        db "NOTHING",0
        align 2
.after: jsr pc,newline
        asl r2
        cmp r2,#4
        bne .on
        asl r2
.on:    cmp r2,#$20
        bne .rom
        jsr pc,home
        jsr r5,say
        db "ROM E000 ",0
        align 2
        clr @#ERRORS
        tst @#$E000             ; the disk controller's
        tst @#ERRORS
        bne .empty
        mov #letters+$2000,r1   ; it is the BK-0010's too, so only the letters are the same
        mov #letters,r2
        mov #$0200,r3
        jsr pc,same
        jsr pc,verdict
        jmp newline
.empty: jsr r5,say
        db "NOTHING",0
        align 2
        jmp newline

; Page r2 (a code) in both windows, with r1 at the first; `home` puts the picture back.
select: mov r2,r1
        swab r1
        mov r1,-(sp)
        asl r1
        asl r1
        asl r1
        asl r1
        bis (sp)+,r1
        bis #$0800,r1
        mov r1,@#SYSTEM
        mov #SCREEN,r1
        rts pc
home:   mov #PAGES,@#SYSTEM
        rts pc

; ---- the traps ----
traps:  jsr r5,say
        db "TRAPS ",0
        align 2
        clr r1
        mov #trapped,@#$08
        mov #trapped,@#$0C
        mov #trapped,@#$10
        mov #trapped,@#$18
        mov #trapped,@#$1C
        dw $7A00                ; no instruction of this processor's
        bpt
        iot
        emt 1
        trap 2
        clr @#ERRORS
        halt                    ; the board makes this a bus error
        tst @#$FF80              ; where no register is
        cmp @#ERRORS,#2
        beq .right
        dec r1
.right: sub #5,r1
        mov r1,r0
        mov #error,@#$08
        jsr pc,verdict
        jmp newline
trapped:
        inc r1
        rti
error:  inc @#ERRORS
        rti

; ---- the processor's loops while its timer counts 200 ----
speed:  jsr r5,say
        db "LOOPS ROM ",0
        align 2
        mov #timed,r1
        mov #FAST,r2
.copy:  mov (r1)+,(r2)+
        cmp r1,#timed_end
        bne .copy
        jsr pc,timed
        mov r1,r0
        jsr pc,number
        jsr r5,say
        db " RAM ",0
        align 2
        jsr pc,@#FAST
        mov r1,r0
        jsr pc,number
        jsr pc,newline
        mov #BIG,r0
        beq .end
        mov #frame,@#FRAMEV     ; and the timer's counts in a frame
        mov #$0000,@#KEYDATA
        mtps #0
        clr @#FRAMES
.first: tst @#FRAMES
        beq .first
        mov #$FFFF,@#LIMIT
        mov #$10,@#CONTROL
.next:  cmp @#FRAMES,#5
        blo .next
        mov @#COUNTER,r1
        clr @#CONTROL
        jsr r5,say
        db "FOUR FRAMES ",0
        align 2
        mov r1,r0
        neg r0
        jsr pc,number
        jsr pc,newline
.end:   rts pc
timed:  clr r1
        clr @#CONTROL
        mov #200,@#LIMIT
        mov #$14,@#CONTROL
.loop:  inc r1
        bit #$80,@#CONTROL
        beq .loop
        clr @#CONTROL
        rts pc
timed_end:
frame:  inc @#FRAMES
        rti

; ---- the disk controller ----
disks:  jsr r5,say
        db "DISKS ",0
        align 2
        clr @#ERRORS
        mov #$11,@#DISK         ; drive 0 and its motor
        mov @#DISK,r1
        tst @#DISK+2
        tst @#ERRORS
        bne .none
        mov r1,r0
        jsr pc,hex
        clr @#DISK
        jmp newline
.none:  jsr r5,say
        db "NONE",0
        align 2
        jmp newline

; ---- the picture ----
; The four colours, and below them each dot by itself, as a black and white set shows them.
colours:
        mov #SCREEN+224*64,r1
        mov #16,r3
.line:  mov #.words,r2
        jsr pc,.eight
        jsr pc,.eight
        jsr pc,.eight
        jsr pc,.eight
        dec r3
        bne .line
        mov #16,r3
.dots:  mov #32,r4
.word:  mov (r2),(r1)+
        dec r4
        bne .word
        bit #3,r3
        bne .same
        tst (r2)+
.same:  dec r3
        bne .dots
        rts pc
.eight: mov #8,r4
.fill:  mov (r2),(r1)+
        dec r4
        bne .fill
        tst (r2)+
        rts pc
.words: dw 0,$5555,$AAAA,$FFFF,$1111,$0F0F,$3333,$00FF,0

; Up by a screen's height a line at a time, and the quarter that the bit 9 leaves.
scrolls:
        mov #$02D8,r1
        mov #256,r2
.up:    incb r1
        bic #$FD00,r1
        bis #$0200,r1
        mov r1,@#SCROLL
        jsr pc,short
        dec r2
        bne .up
        mov #$00D8,@#SCROLL
        cmp @#SCROLL,#$00D8
        beq .held
        inc @#FAULTS
.held:  jsr pc,long
        mov #$02D8,@#SCROLL
        jsr r5,say
        db "SCROLL ",0
        align 2
        mov @#FAULTS,r0
        jsr pc,verdict
        jmp newline
short:  mov #300,r0
wait:   dec r0
        bne wait
        rts pc
long:   clr r0
        br wait

palettes:
        jsr r5,say
        db "16 PALETTES, TWO SCREENS ",0
        align 2
        mov #SCREEN,r1          ; what is on the screen goes to the other page, upside down
        mov #$C000,r2
        mov #$1F00,@#SYSTEM     ; pages 1 and 6
.copy:  mov (r1)+,-(r2)
        cmp r1,#$8000
        bne .copy
        jsr pc,home
        clr r1
.next:  mov r1,@#KEYDATA
        jsr pc,.frames
        mov r1,r2
        bis #$8000,r2
        mov r2,@#KEYDATA
        jsr pc,.frames
        add #$0100,r1
        cmp r1,#$1000
        bne .next
        clr @#KEYDATA
        jmp newline
.frames: mov @#FRAMES,r0
        add #3,r0
.till:  cmp @#FRAMES,r0
        bne .till
        rts pc

; ---- the sounds ----
; The speaker, then the AY's channels one by one and its noise (a word picks the register, a byte writes it, both
; inverted), and a saw-tooth for the Covox, while the AY's register 15 takes it.
sounds: mov #400,r1
        mov #200,r2
.wave:  mov #$40,@#SYSTEM
        mov r2,r0
        jsr pc,wait
        clr @#SYSTEM
        mov r2,r0
        jsr pc,wait
        bit #7,r1
        bne .same
        dec r2
.same:  dec r1
        bne .wave
        mov #.tune,r1
.pair:  movb (r1)+,r0
        bmi .covox
        com r0
        mov r0,@#PORT
        movb (r1)+,r0
        com r0
        movb r0,@#PORT
        tstb -2(r1)
        bne .pair
        jsr pc,long             ; register 0 ends a chord
        jsr pc,long
        br .pair
.covox: mov #$FFF0,@#PORT
        mov #150,r2
.tooth: clr r1
.step:  movb r1,@#PORT
        mov #10,r0
        jsr pc,wait
        add #16,r1
        cmp r1,#256
        bne .step
        dec r2
        bne .tooth
        clrb @#PORT
        rts pc
.tune:  db 1,1,7,$3E,8,15,0,0
        db 3,0,2,200,7,$3D,8,0,9,15,0,0
        db 5,0,4,150,7,$3B,9,0,10,15,0,0
        db 6,10,7,$1F,10,12,0,0
        db 10,16,11,0,12,8,13,8,7,$3B,0,0
        db 10,0,7,$3F,0,0,$FF
        align 2

; ---- the keyboard and the joystick ----
keyboard:
        jsr r5,say
        db "DONE",0
        align 2
        mov #pressed,@#KEYVEC
        mov #$80,@#KEYVEC+2
        mov #altered,@#ALTVEC
        mov #$80,@#ALTVEC+2
        clr @#KEYS
        clr @#ERRORS
        clr @#KEYST
        tst @#KEYDATA
        mtps #0
        mov #-1,@#WAS
.again: mov @#PORT,r1
        bic #$FF00,r1
        mov @#SYSTEM,r2
        bic #$FFBF,r2
        cmp r1,@#WAS
        bne .show
        cmp r2,@#WAS+2
        bne .show
        cmp @#KEYS,@#WAS+4
        bne .show
        cmp @#ERRORS,@#WAS+6
        beq .again
.show:  mov r1,@#WAS
        mov r2,@#WAS+2
        mov @#KEYS,@#WAS+4
        mov @#ERRORS,@#WAS+6
        mov #TEXT+$400,@#COPY
        jsr r5,at
        dw 19
        jsr r5,say
        db "KEY ",0
        align 2
        mov @#CODE,r0
        jsr pc,hexb
        jsr pc,space
        mov @#CODE,r0
        bic #$FF80,r0
        cmp r0,#$20
        blo .blank
        cmp r0,#$60
        blo .letter
.blank: mov #' ',r0
.letter: jsr pc,putc
        jsr r5,say
        db " BY ",0
        align 2
        mov @#VECTOR,r0
        jsr pc,hexb
        mov #.down,r1
        tst @#WAS+2
        beq .held
        mov #.up,r1
.held:  jsr pc,space
        mov #4,r2
.word:  movb (r1)+,r0
        jsr pc,putc
        dec r2
        bne .word
        jsr r5,say
        db " NO ",0
        align 2
        mov @#WAS+4,r0
        jsr pc,number
        jsr pc,newline
        jsr r5,say
        db "STICK ",0
        align 2
        mov @#WAS,r1
        mov #8,r2
.bit:   mov #'0',r0
        asr r1
        adc r0
        jsr pc,putc
        dec r2
        bne .bit
        jsr r5,say
        db " STOPS ",0
        align 2
        mov @#WAS+6,r0
        jsr pc,number
        br .again
.down:  db "DOWN"
.up:    db "UP  "
pressed: mov #KEYVEC,@#VECTOR
        br taken
altered: mov #ALTVEC,@#VECTOR
taken:  mov @#KEYDATA,@#CODE
        inc @#KEYS
        rti

; ---- the letters ----
clear:  mov #SCREEN,r1
.word:  clr (r1)+
        cmp r1,#$8000
        bne .word
        rts pc
; The line behind the call, of ten rows.
at:     mov (r5)+,r0
        mov r0,-(sp)
        asl r0
        asl r0
        add (sp)+,r0
        asl r0                  ; ten times it
        swab r0
        asr r0
        asr r0                  ; and 64 times that
        bic #$C03F,r0
        add #SCREEN,r0
        mov r0,@#LINE
        mov r0,@#PLACE
        rts r5
space:  mov #' ',r0
        br putc
newline: mov #10,r0
putc:   cmp r0,#10
        bne .draw
        add #640,@#LINE
        mov @#LINE,@#PLACE
        rts pc
.draw:  mov r1,-(sp)
        mov r2,-(sp)
        mov r3,-(sp)
        mov r4,-(sp)
        movb r0,@COPY
        inc @#COPY
        sub #32,r0
        asl r0
        asl r0
        asl r0
        add #letters,r0
        mov @#PLACE,r1
        add #2,@#PLACE
        mov #8,r4
.row:   movb (r0)+,r2
        mov r2,r3
        bic #$FFF0,r2
        movb wide(r2),r2
        bic #$FF00,r2
        asr r3
        asr r3
        asr r3
        asr r3
        bic #$FFF0,r3
        movb wide(r3),r3
        swab r3
        bic #$00FF,r3
        bis r3,r2
        bic @#PAPER,r2
        mov r2,(r1)
        add #64,r1
        dec r4
        bne .row
        mov (sp)+,r4
        mov (sp)+,r3
        mov (sp)+,r2
        mov (sp)+,r1
        rts pc
wide:   db $00,$03,$0C,$0F,$30,$33,$3C,$3F,$C0,$C3,$CC,$CF,$F0,$F3,$FC,$FF
letters: font 8, mirror
        include "../common/ram_pdp11.asm"
        include "../common/say_pdp11.asm"
