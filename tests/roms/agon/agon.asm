; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our own program for the flash of an Agon Light's eZ80, in the place of its operating system. It tests the 512K and the
; processor's own 8K, asks the ESP32 whether it is there, counts loops between two of its frames and a timer's ticks,
; looks for a card, draws the same picture in twenty modes, plays each waveform, and shows what the ESP32 sends for each
; key and the pins of the joysticks. What it writes is also kept at $060000, for the test to read.
        cpu ez80

PB_DR   equ $9A
PB_DDR  equ $9B
PB_ALT1 equ $9C
PB_ALT2 equ $9D
PC_DR   equ $9E
PD_DR   equ $A2
PD_DDR  equ $A3
PD_ALT1 equ $A4
PD_ALT2 equ $A5
CS0_LBR equ $A8
CS0_UBR equ $A9
CS0_CTL equ $AA
SPI_LO  equ $B8
SPI_HI  equ $B9
SPI_CTL equ $BA
SPI_SR  equ $BB
SPI_DAT equ $BC
UART    equ $C0
U_IER   equ $C1
U_FCTL  equ $C2
U_LCTL  equ $C3
U_MCTL  equ $C4
U_LSR   equ $C5
U_MSR   equ $C6
TMR1    equ $83
TMR1_L  equ $84
TMR1_H  equ $85

LOG     equ $060000
VARS    equ $050000
logat   equ VARS                ; 3 bytes: where the next character is kept
frames  equ VARS+3
ticks   equ VARS+4
modeno  equ VARS+7
pins    equ VARS+8              ; the joysticks' as they were
quiet   equ VARS+10             ; not 0: nothing is kept
column  equ VARS+11

        org 0
        di
        stmix
        jp.lil start
        adl 1

        org $100                ; the interrupts' table: 16 bits each
        ds $0C
        dw on_tick              ; timer 1
        ds $32-$0E
        dw on_frame             ; port B, pin 1: the ESP32 has begun a frame

on_frame:
        push af
        ld a,2
        out0 (PB_DR),a          ; this ends the edge's request
        ld a,(frames)
        inc a
        ld (frames),a
        pop af
        ei
        reti.lil
on_tick:
        push af
        push hl
        in0 a,(TMR1)            ; and this the timer's
        ld hl,(ticks)
        inc hl
        ld (ticks),hl
        pop hl
        pop af
        ei
        reti.lil

start:  ld sp,$FFFFF0           ; in the processor's own memory
        ld a,$04
        out0 (CS0_LBR),a
        ld a,$0B
        out0 (CS0_UBR),a
        ld a,$08
        out0 (CS0_CTL),a
        ld a,$28                ; the flash with one wait state
        out0 ($F8),a

        ; ---- the 512K, before anything is kept in it
        ld e,0                  ; what is wrong with it: 0, nothing
        ld b,0
        call memory
        ld b,$FF
        call memory
        push de

        ; ---- the serial line to the ESP32: 1,152,000 bits a second, with both lines that say when
        ld a,$FF                ; the upper half are the joysticks' buttons
        out0 (PD_DR),a
        out0 (PD_DDR),a
        ld a,$0F
        out0 (PD_ALT2),a
        xor a
        out0 (PD_ALT1),a
        ld a,$80
        out0 (U_LCTL),a
        ld a,1
        out0 (UART),a
        xor a
        out0 (U_IER),a
        ld a,$03
        out0 (U_LCTL),a
        ld a,$02
        out0 (U_MCTL),a
        ld a,$07
        out0 (U_FCTL),a

        ld hl,LOG
        ld (logat),hl
        xor a
        ld (quiet),a
        ld (frames),a
        ld hl,0
        ld (ticks),hl

        ; ---- is the ESP32 there?
.ask:   ld hl,poll
        ld b,poll_end-poll
        call send
        ld bc,0
.wait:  in0 a,(U_LSR)
        and 1
        jr nz,.some
        inc bc
        ld a,b
        cp $20
        jr nz,.wait
        jr .ask
.some:  call receive            ; 80 01 and our number
        cp $80
        jr nz,.wait
        call receive
        call receive
        push af

        ld a,0
        call set_mode
        ld hl,title
        call say
        pop af
        cp $5A
        ld hl,good
        jr z,.vdp
        ld hl,bad
.vdp:   push hl
        ld hl,s_vdp
        call say
        pop hl
        call say
        ld hl,s_ram
        call say
        pop de
        ld a,e
        call verdict

        ; ---- the processor's own 8K, but for the stack
        ld hl,$FFE000
        ld bc,$1F00
        ld e,0
.inner: ld a,l
        xor h
        ld (hl),a
        cp (hl)
        jr z,.fine
        ld e,1
.fine:  inc hl
        dec bc
        ld a,b
        or c
        jr nz,.inner
        ld hl,s_inner
        call say
        ld a,e
        call verdict

        ; ---- multiplying and the instructions for 24 bits
        ld hl,s_mlt
        call say
        ld bc,$C935
        mlt bc
        ld a,b
        call hex
        ld a,c
        call hex
        ld hl,s_long
        call say
        ld hl,$12FFFF
        inc hl
        ld (VARS+16),hl
        ld a,(VARS+18)
        call hex
        ld a,(VARS+17)
        call hex

        ; ---- the frames' interrupt and a timer's
        ld a,1                  ; the table is at $0100
        ld i,a
        ld a,$12                ; pin 1: an interrupt when it rises; pin 4, the card's select, stays high
        out0 (PB_DR),a
        ld a,$EF
        out0 (PB_DDR),a
        ld a,$02
        out0 (PB_ALT1),a
        ld a,$CE                ; and pins 7, 6, 3 and 2 are the SPI's
        out0 (PB_ALT2),a
        ld a,$20                ; 18432 / 16: 1000 a second
        ld hl,$0480
        out0 (TMR1_L),l
        out0 (TMR1_H),h
        ld a,$57                ; on, again and again, an interrupt each time, a sixteenth of the clock
        out0 (TMR1),a
        ei
        ld hl,s_loops
        call say
        call frame
        ld hl,0
        ld (ticks),hl
        ld a,(frames)
        ld c,a
.count: inc hl
        ld a,(frames)
        cp c
        jr z,.count
        ld a,(ticks)
        push af
        ld a,h
        call hex
        ld a,l
        call hex
        ld hl,s_ticks
        call say
        pop af
        call hex

        ; ---- a card
        ld a,3
        out0 (SPI_LO),a
        xor a
        out0 (SPI_HI),a
        ld a,$30
        out0 (SPI_CTL),a
        ld a,$02
        out0 (PB_DR),a          ; its select goes low
        ld hl,reset_card
        ld b,16
        ld c,$FF
.card:  ld a,(hl)
        inc hl
        out0 (SPI_DAT),a
.busy:  in0 a,(SPI_SR)
        and $80
        jr z,.busy
        in0 a,(SPI_DAT)
        and c
        ld c,a
        djnz .card
        ld a,$12
        out0 (PB_DR),a
        ld hl,s_card
        call say
        ld a,c
        inc a
        ld hl,none
        jr z,.said
        ld hl,there
.said:  call say
        ld b,90
        call pause

        ; ---- the same picture in each mode
        ld hl,modes
.mode:  ld a,(hl)
        inc hl
        cp $FF
        jr z,.sound
        push hl
        call set_mode
        call picture
        ld b,8
        call pause
        pop hl
        jr .mode

        ; ---- each waveform
.sound: xor a
        call set_mode
        ld hl,s_sound
        call say
        ld b,6
        ld c,0
.wave:  push bc
        ld a,1
        ld (quiet),a
        ld hl,wave
        ld b,wave_end-wave
        call send
        ld a,c
        call putc
        ld hl,note
        ld b,note_end-note
        call send
        xor a
        ld (quiet),a
        ld b,12
        call pause
        pop bc
        inc c
        djnz .wave

        ; ---- what the ESP32 answers to questions, and then the keys, for ever
        ld hl,s_asks
        call say
        ld hl,questions
        ld b,questions_end-questions
        call send
        xor a
        ld (column),a
        ld hl,0
        ld (pins),hl
        ld hl,s_keys
        call say
listen: in0 a,(U_LSR)
        and 1
        jr z,.pins
        call receive
        cp $80
        push af
        ld a,' '
        call nc,say_a           ; a new packet
        pop af
        call hex
        jr listen
.pins:  in0 a,(PC_DR)
        ld h,a
        in0 a,(PD_DR)
        and $F0
        ld l,a
        ld a,(pins)
        cp l
        jr nz,.moved
        ld a,(pins+1)
        cp h
        jr z,listen
.moved: ld a,l
        ld (pins),a
        ld a,h
        ld (pins+1),a
        push hl
        ld hl,s_pins
        call say
        pop hl
        ld a,h
        call hex
        ld a,l
        call hex
        jr listen

; ---- memory: fills the 512K with each address's own bytes, changed by b, and looks at them; e is not 0 after a fault
memory: ld hl,$040000
        ld c,$04
.fill:  ld a,h
        xor l
        xor c
        xor b
        ld (hl),a
        inc hl
        ld a,h
        or l
        jr nz,.fill
        inc c
        ld a,c
        cp $0C
        jr nz,.fill
        ld hl,$040000
        ld c,$04
.look:  ld a,h
        xor l
        xor c
        xor b
        cp (hl)
        jr z,.same
        ld e,1
.same:  inc hl
        ld a,h
        or l
        jr nz,.look
        inc c
        ld a,c
        cp $0C
        jr nz,.look
        ret

; ---- waits for the next frame, or for b of them
frame:  push af
        push bc
        ld a,(frames)
        ld c,a
.wait:  ld a,(frames)
        cp c
        jr z,.wait
        pop bc
        pop af
        ret
pause:  call frame
        djnz pause
        ret

; ---- a character to the ESP32
putc:   push af
.wait:  in0 a,(U_LSR)
        and $20
        jr z,.wait
.ready: in0 a,(U_MSR)
        and $10
        jr z,.ready
        pop af
        out0 (UART),a
        ret
send:   ld a,(hl)
        inc hl
        call putc
        djnz send
        ret
receive:
        in0 a,(U_LSR)
        and 1
        jr z,receive
        in0 a,(UART)
        ret

; ---- text to the screen, and to where the test reads it
say_a:  push hl
        push af
        ld a,(quiet)
        or a
        jr nz,.not
        pop af
        push af
        ld hl,(logat)
        ld (hl),a
        inc hl
        ld (logat),hl
.not:   pop af
        pop hl
        jr putc
say:    ld a,(hl)
        or a
        ret z
        inc hl
        call say_a
        jr say
hex:    push af
        rrca
        rrca
        rrca
        rrca
        call .digit
        pop af
.digit: and 15
        add a,'0'
        cp '9'+1
        jr c,say_a
        add a,7
        jr say_a
verdict:
        or a
        ld hl,good
        jr z,say
        ld hl,bad
        jr say

set_mode:
        ld (modeno),a
        push af
        ld a,22
        call putc
        pop af
        call putc
        ld b,2
        ld a,i                  ; the frames are counted only after the first mode
        or a
        ret z
        jp pause

; ---- the picture: the mode's number, its colours, lines, shapes, a bitmap, a sprite and a window that scrolls
picture:
        ld hl,s_mode
        call say
        ld a,(modeno)
        call hex
        ld a,1
        ld (quiet),a
        ld b,64
        ld c,0
.bars:  ld a,17                 ; a letter in each colour, on the opposite one
        call putc
        ld a,c
        call putc
        ld a,'A'
        call putc
        inc c
        djnz .bars
        ld hl,shapes
        ld de,shapes_end-shapes
.next:  ld a,(hl)
        inc hl
        call putc
        dec de
        ld a,d
        or e
        jr nz,.next
        xor a
        ld (quiet),a
        ret

poll:   db 23,0,$80,$5A
poll_end:
reset_card:
        db $FF,$40,0,0,0,0,$95,$FF,$FF,$FF,$FF,$FF,$FF,$FF,$FF,$FF
modes:  db 1,2,3,4,5,6,7,8,9,12,16,18,19,20,22,24,27,132,136,0,$FF

shapes: db 18,0,1,25,4              ; a line, from here
        dw 40,300
        db 25,5
        dw 600,700
        db 18,0,2,25,4              ; a filled triangle
        dw 700,300
        db 25,4
        dw 1100,300
        db 25,85
        dw 900,650
        db 18,0,3,25,4              ; a circle and a filled one
        dw 300,500
        db 25,149
        dw 400,500
        db 18,3,5,25,4
        dw 640,500
        db 25,157
        dw 760,560
        db 18,0,6,25,4              ; a filled rectangle
        dw 60,120
        db 25,101
        dw 260,240
        db 18,0,7,25,4              ; an ellipse
        dw 1000,800
        db 25,4
        dw 1150,800
        db 25,197
        dw 1040,880
        db 18,0,4,25,4              ; dots, and the area round them filled
        dw 500,150
        db 25,21
        dw 1200,150
        db 25,133
        dw 80,140
        db 23,'~',$FF,$81,$BD,$A5,$A5,$BD,$81,$FF  ; a letter of our own
        db 23,27,0,1,23,27,1        ; a bitmap of 4 by 4
        dw 4,4
        db $FF,0,0,$FF, 0,$FF,0,$FF, 0,0,$FF,$FF, $FF,$FF,$FF,$FF
        db 0,$FF,$FF,$FF, $FF,0,$FF,$FF, $FF,$FF,0,$FF, 0,0,0,0
        db $55,$55,$55,$FF, $AA,$AA,$AA,$FF, $AA,0,0,$FF, 0,$AA,0,$FF
        db 0,0,$AA,$FF, $AA,$AA,0,$FF, 0,$AA,$AA,$FF, $AA,0,$AA,$FF
        db 23,27,3
        dw 100,100
        db 23,27,3
        dw 107,103
        db 23,27,4,0,23,27,5,23,27,6,1,23,27,11,23,27,13 ; and as a sprite
        dw 140,90
        db 23,27,7,1,23,27,15
        db 28,2,24,12,20            ; a window for text, with more lines than it has
        db 17,7,17,132,12
        db "ONE",13,10,"TWO ~~",13,10,"THREE",13,10,"FOUR",13,10,"FIVE",13,10,"SIX"
        db 26,17,15,17,128,23,1,0
shapes_end:

wave:   db 23,0,$85,0,4
wave_end:
note:   db 23,0,$85,0,0,100         ; its number comes before this
        dw 440,150
        db 23,0,$85,1,0,60
        dw 660,100
note_end:

questions:
        db 23,0,$82                 ; where the cursor is
        db 23,0,$84                 ; the colour of a dot
        dw 0,0
        db 23,0,$86                 ; the mode
        db 23,0,$87,0               ; the time
        db 23,0,$88
        dw 0,0
        db $FF                      ; the keyboard, as it is
        db 23,0,$89,0               ; and the mouse on
questions_end:

title:  db "VITRINE AGON TEST",13,10,10,0
s_vdp:  db "VDP ",0
s_ram:  db "RAM 512K ",0
s_inner:
        db "INNER RAM ",0
s_mlt:  db "MLT ",0
s_long: db " LONG ",0
s_loops:
        db 13,10,"LOOPS ",0
s_ticks:
        db " TICKS ",0
s_card: db 13,10,"CARD ",0
s_mode: db "MODE ",0
s_sound:
        db "SOUND",13,10,0
s_asks: db "ANSWERS AND KEYS",13,10,0
s_keys: db "DONE",13,10,0
s_pins: db " P=",0
good:   db "GOOD",13,10,0
bad:    db "BAD",13,10,0
none:   db "NONE",13,10,0
there:  db "THERE",13,10,0
