; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our own ROM for the EXL 100's second processor, which has the infrared receiver and the speech chip: 4K at $F000. It
; turns a byte from the main processor (main.asm) round, or speaks for the byte 1, and sends each key's number and then 62.
; The second joystick's have $40 added.

        cpu tms7000
; Port B
NO_WRITE equ $01                ; to the speech chip, and
NO_READ equ $02                 ; from it
CALL    equ $04                 ; falling: the main processor's interrupt
NO_MAIN equ $20                 ; low: its byte is at port C
LATCH   equ $40                 ; rising: port C goes to it
IDLE    equ NO_WRITE|NO_READ|CALL|NO_MAIN
KEY     equ 10
BITS    equ 11
LAST    equ 12

        org $F000
start:  dint
        mov %60,b
        ldsp
        movp %$2A,p0
        movp %IDLE,p6
        movp %$FF,p11           ; port D is written, and port C read
        movp %0,p9
        movp p4,a
        and %4,a
        mov a,r(LAST)
        mov %$FF,a              ; the speech chip starts afresh
        call @speak

wait:   btjop %2,p0,key
        btjop %$20,p0,.other
        movp p4,a
        and %4,a
        cmp r(LAST),a
        jeq wait
        mov a,r(LAST)
        movp %IDLE-NO_MAIN,p6
        movp p8,a
        movp %IDLE,p6
        cmp %1,a
        jeq say
        inv a
        call @send
        jmp wait

.other: br @stick

; A to the main processor
send:   movp %$FF,p9
        movp a,p8
        movp %IDLE+LATCH,p6
        movp %IDLE-CALL,p6
        movp %IDLE,p6
        movp %0,p9
        rets

; the words, which are ours: a buzz that rises twice
say:    mov %$60,a
        call @speak
        clr b
.next:  lda @speech(b)
        call @speak
        inc b
        cmp %speechend-speech,b
        jne .next
.talks: movp p4,a               ; until the chip has something to say
        btjo %8,a,.talks
        movp %0,p11
.status:
        movp %IDLE-NO_READ,p6
        call @.moment
        movp p10,a
        movp %IDLE,p6
        btjo %$80,a,.status     ; it still talks
        movp %$FF,p11
        call @send
        br @wait
.moment: mov %20,r(BITS)
.wait:  djnz r(BITS),.wait
        rets

; A to the speech chip
speak:  movp a,p10
        movp %IDLE-NO_WRITE,p6
        mov %10,r(BITS)
.busy:  djnz r(BITS),.busy
.ready: btjop %$80,p4,.ready
        movp %IDLE,p6
        rets

; A key: a pulse, a pulse, and then six bits, the lowest first, each followed by its opposite
key:    btjop %2,p0,key
.start: btjop %2,p0,.first
        jmp .start
.first: btjop %2,p0,.first
        mov %6,r(BITS)
        mov %152,b              ; to the middle of the first bit
        call @.delay
.bit:   movp p0,a
        rrc a
        rrc a
        rrc r(KEY)
        mov %189,b
        call @.delay
        djnz r(BITS),.bit
        mov r(KEY),a
        rr a
        rr a
        and %$3F,a
        call @send
        br @wait
.delay: nop                     ; fourteen cycles each
        djnz b,.delay
        rets

; The second joystick, whose chip runs at 320 kHz in place of 455, on a line of its own
stick:  btjop %$20,p0,stick
.start: btjop %$20,p0,.first
        jmp .start
.first: btjop %$20,p0,.first
        mov %6,r(BITS)
        mov %160,b
        call @.delay
.bit:   movp p0,a
        rl a
        rl a
        rlc a
        rrc r(KEY)
        mov %198,b
        call @.delay
        djnz r(BITS),.bit
        mov r(KEY),a
        rr a
        rr a
        and %$3F,a
        or %$40,a
        call @send
        br @wait
.delay: nop                     ; nineteen cycles each
        nop
        djnz b,.delay
        rets

speech: db $25,$90,$D1,$C3,$C3,$E3,$D4,$A0,$C6,$35,$AB,$65,$6D,$6A,$5F,$A7,$BA,$D6,$A0,$C6,$35,$AB,$65,$6D,$6A,$5F,$A7,$BA,$3E
        db 0,0,0
speechend:

none:   reti
        org $FFF8
        dwbe none,none,none,start
