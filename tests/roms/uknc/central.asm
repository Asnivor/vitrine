; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; What the UKNC's central processor runs. The peripheral one puts it at $E000 of this processor's HALT mode memory and lets
; it go. It tests its 56K with registers alone, copies the second part below and goes on there in the USER mode, where the
; device registers are. Its words go over the first channel to the peripheral processor, which writes them on the screen, with
; a nought at the end; after that it answers every byte on the second channel with one more than it.

        cpu pdp11
        org $E000

SENDST  equ $FF74               ; the first channel's sender
SEND    equ $FF76
TWOST   equ $FDB0               ; the second's receiver, and its sender
TWO     equ $FDB2
TWOSEND equ $FDB6
THREE   equ $FDBE               ; the third's sender
NETWORK equ $FD70
SERIAL  equ $FD78
PLANE   equ $FDA0               ; a plane address, and the word there
PLANED  equ $FDA2

HOME    equ $1000               ; where the USER mode's part goes
ERRORS  equ $0400
FRAMES  equ $0402

        dw begin,$01E0
        dw halted,$01E0
        ds $E078-$,0
        dw halted,$01E0,halted,$01E0

begin:  clr r1
        mov #$E000,r2
        mov #.tested,r5
        jmp ram
.tested:
        mov #$0200,sp
        mov r0,r4
        mov #user,r1
        mov #HOME,r2
.copy:  mov (r1)+,(r2)+
        cmp r1,#user_end
        blo .copy
        mov #HOME,r0            ; the HALT mode's own way out: the address, the status and START
        dw $001A
        mov #$80,r0
        dw $001C
        dw $0008
halted: br halted
        include "../common/ram_pdp11.asm"

; ---- from here on in the USER mode, at HOME: no address of its own but by distance ----
        align 2
user:   mov #error-user+HOME,@#$04
        mov #$80,@#$06
        mov #event-user+HOME,@#$40
        mov #$80,@#$42
        jsr r5,say
        db "CENTRAL RAM TO E000 ",0
        align 2
        mov r4,r0
        jsr pc,verdict
        jsr r5,say
        db 10,"ARITHMETIC ",0
        align 2
        clr r3
        mov #300,r0             ; the products and shifts that the 1801VM1 lacks
        mul #1000,r0
        cmp r0,#4
        beq .one
        inc r3
.one:   cmp r1,#$93E0
        beq .two
        inc r3
.two:   add #7,r1
        div #1000,r0
        cmp r0,#300
        beq .three
        inc r3
.three: cmp r1,#7
        beq .four
        inc r3
.four:  ash #5,r1
        cmp r1,#224
        beq .five
        inc r3
.five:  clr r0
        ashc #12,r0
        cmp r0,#14
        beq .six
        inc r3
.six:   mov r3,r0
        jsr pc,verdict

        jsr r5,say
        db 10,"CENTRAL PLANES ",0
        align 2
        mov #$1234,@#$0600      ; the word at $0600 is at the plane address $0300
        mov #$0300,@#PLANE
        mov @#PLANED,r0
        sub #$1234,r0
        mov #$4321,@#PLANED
        cmp @#$0600,#$4321
        beq .same
        inc r0
.same:  jsr pc,verdict

        jsr r5,say
        db 10,"NETWORK ",0
        align 2
        mov #NETWORK,r1
        jsr pc,loopback
        jsr r5,say
        db " SERIAL ",0
        align 2
        mov #SERIAL,r1
        jsr pc,loopback

        jsr r5,say
        db 10,"CENTRAL FRAME ",0
        align 2
        clr @#FRAMES
        clr @#ERRORS
        mtps #0
        clr r1
        clr r2
.wait:  inc r2                  ; the event may be off: then this ends the wait
        beq .count
        cmp @#FRAMES,#2         ; the first may have waited since before
        blo .wait
.count: inc r1
        cmp @#FRAMES,#2
        beq .count
        mtps #$80
        mov r1,r0
        jsr pc,hex
        jsr r5,say
        db " NOTHING AT F000 ",0
        align 2
        tst @#$F000
        mov @#ERRORS,r0
        dec r0
        jsr pc,verdict
        jsr r5,say
        db 10,0
        align 2
        clr r0
        jsr pc,putc

        mov #answer-user+HOME,@#$0130
        mov #$80,@#$0132
        mov #$40,@#TWOST
        mtps #0
.rest:  wait
        br .rest

; The port at r1 gives back what it sends.
loopback:
        mov #4,4(r1)
        tst 2(r1)
        mov #$5A,6(r1)
        clr r2
.wait:  inc r2
        beq .late
        tstb (r1)
        bpl .wait
        mov 2(r1),r0
        sub #$5A,r0
        br .end
.late:  mov #1,r0
.end:   clr 4(r1)
        jmp verdict

putc:   tstb @#SENDST
        bpl putc
        movb r0,@#SEND
        rts pc
error:  inc @#ERRORS
        rti
event:  inc @#FRAMES
        rti
answer: mov r0,-(sp)
        mov @#TWO,r0
        inc r0
        mov r0,@#TWOSEND
        mov r0,@#THREE
        mov (sp)+,r0
        rti
        include "../common/say_pdp11.asm"
user_end:
