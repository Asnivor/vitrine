; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; What both of the DVK's boards run, in RAM: the board's own part has tested the memory with registers alone, copied this to
; HOME and come here with the stack set, interrupts off and r4 nought if the memory was good. TOP is the end of what was
; tested. It waits for the terminal, says what the machine has, tries the traps, the clock and the console's interrupts, the
; disk controller's registers and the graphics card, and then shows the codes that the keyboard sends.
; No address in it is its own but by distance.

VARS    equ $0400
ERRORS  equ VARS+0
FRAMES  equ VARS+2
SENT    equ VARS+4
KEYS    equ VARS+6
CODES   equ VARS+8              ; the last sixteen
COPY    equ VARS+24
STOPS   equ VARS+26             ; the console's interrupts, which the board's part counts
TEXT    equ $0600               ; all the words again, for whoever reads the memory

HOME    equ $1000
SYSTEM  equ $FFCE
INST    equ $FF70               ; the line to the terminal
IN      equ $FF72
OUTST   equ $FF74
OUT     equ $FF76
KMD     equ $F460               ; the DVK-3's disks
RX      equ $FE78               ; the DVK-2's
KGD     equ $FDA0               ; the graphics: control, data, address, the beam

body:   mov #error-body+HOME,r1
        clr r2
.vector: mov r1,(r2)+
        mov #$80,(r2)+
        cmp r2,#$0100
        bne .vector
        clr r2
        mov #VARS,r1
.clear: clr (r1)+
        cmp r1,#VARS+28
        bne .clear
        mov #TEXT,@#COPY

        clr r1                  ; the terminal says when it is ready; a dumb one never does
        mov #8,r2
.ready: tstb @#INST
        bmi .there
        dec r1
        bne .ready
        dec r2
        bne .ready
.there: tst @#IN

        jsr r5,say
        db 12,"VITRINE TESTS THE DVK",10,10,"RAM 0000 TO ",0
        align 2
        mov #TOP,r0
        jsr pc,hex
        jsr pc,space
        mov r4,r0
        jsr pc,verdict
        jsr r5,say
        db 10,"C000 TO E000 ",0
        align 2
        clr @#ERRORS
        mov @#$C000,r1
        mov r1,@#$C000
        tst @#ERRORS
        beq .ram
        jsr r5,say              ; a language's ROM, which holds the same as the console's here
        db "ROM ",0
        align 2
        clr r0
        mov #$C000,r1
        mov #$E000,r2
.word:  cmp (r1)+,(r2)+
        beq .same
        inc r0
.same:  cmp r1,#$D800          ; the registers hide the console's last quarter
        bne .word
        br .third
.ram:   jsr r5,say
        db "RAM ",0
        align 2
        mov #$C000,r1
        mov #$E000,r2
        mov pc,r5
        add #.back-$,r5
        jmp ram
.back:

.third: jsr pc,verdict
        mov #4,@#SYSTEM         ; the first quarter of the 1801VM1's ROM alone; the other board has no such register

        jsr r5,say
        db 10,"TRAPS ",0
        align 2
        mov #trapped-body+HOME,r2
        mov r2,@#$0C
        mov r2,@#$10
        mov r2,@#$18
        mov r2,@#$1C
        clr r1
        bpt
        iot
        emt 1
        trap 2
        clr @#ERRORS
        dw $F000                ; no instruction
        tst @#$F000             ; nothing there
        add @#ERRORS,r1
        sub #6,r1
        mov r1,r0
        jsr pc,verdict

        jsr r5,say
        db 10,"CLOCK ",0
        align 2
        mov #event-body+HOME,@#$40
        clr @#FRAMES
        mtps #0
        clr r1
.first: dec r1
        beq .none
        cmp @#FRAMES,#2         ; the first may have waited since before
        blo .first
        clr r0
.count: inc r0
        cmp @#FRAMES,#2
        beq .count
        jsr pc,number
        jsr r5,say
        db " LOOPS",0
        align 2
        br .console
.none:  jsr r5,say
        db "NONE",0
        align 2

.console: jsr r5,say
        db 10,"CONSOLE ",0
        align 2
        mov #sent-body+HOME,@#$34
        clr @#SENT
        mov #$40,@#OUTST        ; five dots, by interrupts
.dots:  cmp @#SENT,#5
        blo .dots
        clr @#OUTST
        clr r0
        jsr pc,verdict

        jsr r5,say
        db 10,"DISKS ",0
        align 2
        clr @#ERRORS
        mov #KMD,r1
        tst (r1)
        tst @#ERRORS
        beq .disk
        clr @#ERRORS
        mov #RX,r1
        tst (r1)
        tst @#ERRORS
        beq .disk
        jsr r5,say
        db "NONE",0
        align 2
        br .graphics
.disk:  mov r1,r0
        jsr pc,hex
        jsr pc,space
        mov #$4000,(r1)         ; begin again; then it is done, and that is the bit 5
        clr r2
.busy:  bit #$20,(r1)
        bne .done
        dec r2
        bne .busy
.done:  mov (r1),r0
        jsr pc,hex
        jsr pc,space
        mov (r1),r0
        com r0
        bic #$FFDF,r0
        jsr pc,verdict

.graphics: jsr r5,say
        db 10,"GRAPHICS ",0
        align 2
        clr @#ERRORS
        tst @#KGD
        tst @#ERRORS
        beq .card
        jsr r5,say
        db "NONE",0
        align 2
        br .keys
.card:  jsr pc,graphics
        jsr pc,verdict

.keys:  jsr r5,say
        db 10,"DONE",7,10,10,0
        align 2
        mov #pressed-body+HOME,@#$30
        clr @#KEYS
        mov #$40,@#INST
        mtps #0
.show:  mov #TEXT+$200,@#COPY
        jsr r5,say
        db 13,"KEYS ",0
        align 2
        mov @#KEYS,r1
        mov @#STOPS,r3
        mov r1,r0
        jsr pc,hexb
        jsr r5,say
        db " HALTS ",0
        align 2
        mov r3,r0
        jsr pc,hexb
        jsr r5,say
        db " CODES ",0
        align 2
        mov #CODES,r2
.code:  movb (r2)+,r0
        jsr pc,hexb
        jsr pc,space
        cmp r2,#CODES+16
        bne .code
.wait:  cmp r3,@#STOPS
        bne .show
        cmp r1,@#KEYS
        beq .wait
        br .show

; The card's 16K, a byte at a time, and then a picture of 400 by 286: a frame, and lines at every slope.
graphics:
        mov #KGD+2,r1
        clr r0
        clr r2
.fill:  mov r2,2(r1)
        mov r2,r3
        swab r3
        add r2,r3
        movb r3,(r1)
        inc r2
        cmp r2,#$4000
        bne .fill
        clr r2
.check: mov r2,2(r1)
        mov r2,r3
        swab r3
        add r2,r3
        sub (r1),r3
        bic #$FF00,r3
        bis r3,r0
        clr (r1)
        inc r2
        cmp r2,#$4000
        bne .check
        mov r0,-(sp)
        mov #$C000,-2(r1)       ; the graphics alone
        clr r2
        mov #286,r3
.line:  mov #50,r4
.byte:  mov r2,2(r1)
        mov r2,r0               ; a pattern that no two lines share
        xor r3,r0
        cmp r3,#260             ; a solid part at the top
        blo .put
        mov #$FF,r0
.put:   movb r0,(r1)
        inc r2
        dec r4
        bne .byte
        dec r3
        bne .line
        clr r2
        mov #6,r4
.hold:  dec r2
        bne .hold
        dec r4
        bne .hold
        mov #$8000,-2(r1)       ; over the text
.both:  dec r2
        bne .both
        clr r2                  ; and all but the last lines cleared
.clear: mov r2,2(r1)
        clr (r1)
        inc r2
        cmp r2,#270*50
        bne .clear
        mov (sp)+,r0
        rts pc

trapped: inc r1
        rti
error:  inc @#ERRORS
        rti
event:  inc @#FRAMES
        rti
sent:   inc @#SENT
        cmp @#SENT,#5
        bhis .last
        movb #'.',@#OUT
        rti
.last:  clr @#OUTST
        rti
pressed: mov r1,-(sp)
        mov #CODES+15,r1        ; the last sixteen, the newest first
.move:  movb -1(r1),(r1)
        dec r1
        cmp r1,#CODES
        bne .move
        movb @#IN,(r1)
        inc @#KEYS
        mov (sp)+,r1
        rti

space:  mov #' ',r0
putc:   tstb @#OUTST
        bpl putc
        movb r0,@#OUT
        cmp r0,#32
        blo .end
        mov r1,-(sp)
        mov @#COPY,r1
        movb r0,(r1)+
        mov r1,@#COPY
        mov (sp)+,r1
.end:   rts pc
        include "../common/say_pdp11.asm"
        include "../common/ram_pdp11.asm"
        align 2
body_end:
