; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Intellivision, in the place of its EXEC. It tests the three memories and the STIC's
; registers, measures a frame with the bus requests in it, and lets two objects touch. If they are there it tries the
; Intellivoice, the Entertainment Computer System and a cartridge of ours. Then it shows every colour, coloured squares
; and eight objects of all sizes, plays tones, noise and an envelope, and writes the code of each key, button and
; direction of both controllers and each key of the computer. Enter on the first controller changes to
; foreground/background colours. The words stand in ASCII in the 8-bit RAM too.
        cpu cp1610
FRAMES  equ $2F0
HAND1   equ $2F2                ; the last code, and how many there were
HAND2   equ $2F4
KEYS    equ $2F6
STACK   equ $300
CARDS   equ $200
TEXT    equ $100
SOUND   equ $1F0
ECS     equ $F0
WHITE   equ 7

        org $1000
        j start
        nop
; ---- the interrupt, at 1004h ----
        pshr r0
        gswd r0
        pshr r0
        mvo r0,$20
        mvi FRAMES,r0
        incr r0
        mvo r0,FRAMES
        pulr r0
        rswd r0
        pulr r0
        pulr pc

start:  dis
        mvii #STACK,sp
; ---- the RAM of 16 bits ----
        mvii #CARDS,r4
.fill:  movr r4,r0
        xori #$A5A5,r0
        mvo@ r0,r4
        cmpi #$360,r4
        bneq .fill
        mvii #CARDS,r4
.read:  movr r4,r1
        movr r4,r2
        xori #$A5A5,r1
        mvi@ r4,r0
        cmpr r1,r0
        bneq .bad
        comr r0
        mvo@ r0,r2
        cmpi #$360,r4
        bneq .read
        mvii #CARDS,r4
.again: movr r4,r1
        xori #$5A5A,r1
        mvi@ r4,r0
        cmpr r1,r0
        bneq .bad
        cmpi #$360,r4
        bneq .again
; ---- and of 8 bits ----
        mvii #TEXT,r4
.bytes: movr r4,r0
        comr r0
        mvo@ r0,r4
        cmpi #SOUND,r4
        bneq .bytes
        mvii #TEXT,r4
.check: movr r4,r1
        comr r1
        andi #$FF,r1
        mvi@ r4,r0
        cmpr r1,r0
        bneq .bad
        cmpi #SOUND,r4
        bneq .check
        clrr r3
        b .clear
.bad:   mvii #1,r3
.clear: clrr r0
        mvii #CARDS,r4
.zero:  mvo@ r0,r4
        cmpi #$360,r4
        bneq .zero
        mvii #' ',r0
        mvii #TEXT,r4
.blank: mvo@ r0,r4
        cmpi #SOUND,r4
        bneq .blank
        tstr r3
        bneq .fault
        jsr r5,say
        dw CARDS,TEXT
        db "RAM GOOD"
        dw 0
        b graphics
.fault: jsr r5,say
        dw CARDS,TEXT
        db "RAM FAULT"
        dw 0

; ---- the graphics RAM, written at one address and read at others ----
graphics:
        mvii #$7800,r4
.fill:  movr r4,r0
        swap r0
        addr r4,r0
        mvo@ r0,r4
        cmpi #$7A00,r4
        bneq .fill
        mvii #$3C00,r4
        mvii #$7800,r5
.read:  movr r5,r1
        swap r1
        addr r5,r1
        andi #$FF,r1
        incr r5
        mvi@ r4,r0
        cmpr r1,r0
        bneq .fault
        cmpi #$7A00,r5
        bneq .read
        mvi $3008,r0            ; the ROM's exclamation mark, which is a frame
        cmpi #$7C,r0
        bneq .fault
        jsr r5,say
        dw CARDS+10,TEXT+12
        db "GRAM GOOD"
        dw 0
        b registers
.fault: jsr r5,say
        dw CARDS+10,TEXT+12
        db "GRAM FAULT"
        dw 0

; ---- the STIC's registers ----
registers:
        clrr r0
        mvo r0,0
        mvi 0,r1
        cmpi #$3800,r1
        bneq .fault
        comr r0
        mvo r0,$18
        mvi $18,r1
        cmpi #$3FFE,r1          ; never with itself
        bneq .fault
        mvii #$3FF5,r1
        mvo r1,$402C            ; the border, at another address
        mvi $6C,r2
        cmpr r1,r2
        bneq .fault
        jsr r5,say
        dw CARDS+20,TEXT+24
        db "STIC GOOD"
        dw 0
        b picture
.fault: jsr r5,say
        dw CARDS+20,TEXT+24
        db "STIC FAULT"
        dw 0

picture:
        clrr r0
        mvii #1,r4              ; all but the first, which has been
.wipe:  mvo@ r0,r4
        cmpi #$34,r4
        bneq .wipe
        mvi $21,r0              ; the colour stack
        mvii #1,r0
        mvo r0,$28
        mvii #4,r0
        mvo r0,$29
        mvii #8,r0
        mvo r0,$2A
        mvii #11,r0
        mvo r0,$2B
        mvii #9,r0
        mvo r0,$2C
        clrr r4                 ; a card of the graphics RAM is solid, and the next a triangle
        mvii #$3808,r4
        clrr r0
        comr r0
        mvii #8,r1
.solid: mvo@ r0,r4
        decr r1
        bneq .solid
        mvii #$80,r0
.slope: mvo@ r0,r4
        sar r0
        xori #$80,r0
        cmpi #$3818,r4
        bneq .slope

; ---- the time of a frame ----
        eis
        jsr r5,wait
        jsr r5,wait
        clrr r1
        mvi FRAMES,r0
.count: incr r1
        cmp FRAMES,r0
        beq .count
        subi #520,r1
        bmi .fault
        cmpi #26,r1
        bge .fault
        jsr r5,say
        dw CARDS+30,TEXT+36
        db "TIME GOOD"
        dw 0
        b touch
.fault: jsr r5,say
        dw CARDS+30,TEXT+36
        db "TIME FAULT"
        dw 0

; ---- two objects, of which only one is seen ----
touch:  jsr r5,wait
        mvii #$350,r0           ; ($50 across)
        mvo r0,0
        mvii #$154,r0
        mvo r0,1
        mvii #$50,r0
        mvo r0,8
        mvo r0,9
        mvii #$80A,r0
        mvo r0,$10
        mvo r0,$11
        jsr r5,wait
        clrr r0                 ; what the first frame did with old places
        mvo r0,$18
        mvo r0,$19
        jsr r5,wait
        mvi $18,r0
        cmpi #$3C02,r0
        bneq .fault
        mvi $19,r0
        cmpi #$3C01,r0
        bneq .fault
        jsr r5,say
        dw CARDS+40,TEXT+48
        db "HITS GOOD"
        dw 0
        b voice
.fault: jsr r5,say
        dw CARDS+40,TEXT+48
        db "HITS FAULT"
        dw 0

; ---- the Intellivoice ----
voice:  mvi $80,r0
        cmpi #$8000,r0
        bneq .none
        mvii #$400,r0
        mvo r0,$81
        mvii #64,r1
        clrr r0
.fill:  mvi $81,r2
        tstr r2
        bneq .fault
        mvo r0,$81
        decr r1
        bneq .fill
        mvi $81,r2
        cmpi #$8000,r2
        bneq .fault
        mvii #1,r0
        mvo r0,$80
        jsr r5,say
        dw CARDS+50,TEXT+60
        db "VOICE GOOD"
        dw 0
        b .none
.fault: jsr r5,say
        dw CARDS+50,TEXT+60
        db "VOICE BAD"
        dw 0
.none:

; ---- the Entertainment Computer System: its pages and its RAM ----
        mvi $7000,r0
        cmpi #$7070,r0
        bneq .no_ecs
        mvi $2000,r0
        cmpi #$FFFF,r0
        bneq .ecs_bad
        mvii #$2A51,r0
        mvo r0,$2FFF
        mvi $2000,r0
        cmpi #$2020,r0
        bneq .ecs_bad
        mvii #$EA51,r0
        mvo r0,$EFFF
        mvi $E000,r0
        cmpi #$E0E0,r0
        bneq .ecs_bad
        mvii #$7A51,r0
        mvo r0,$7FFF
        mvi $7000,r0
        cmpi #$FFFF,r0
        bneq .ecs_bad
        mvii #$155,r0
        mvo r0,$4100
        mvi $4100,r0
        cmpi #$55,r0
        bneq .ecs_bad
        mvii #$7F,r0            ; its port A drives the keyboard
        mvo r0,ECS+8
        jsr r5,say
        dw CARDS+60,TEXT+72
        db "ECS GOOD"
        dw 0
        b .no_ecs
.ecs_bad:
        jsr r5,say
        dw CARDS+60,TEXT+72
        db "ECS FAULT"
        dw 0
.no_ecs:
        mvi $5000,r0
        cmpi #$2A55,r0
        bneq .no_cart
        jsr r5,$5001
.no_cart:

; ---- every colour, and coloured squares ----
        mvii #CARDS+100,r4
        clrr r1
.colour: movr r1,r0
        andi #7,r0
        xori #$808,r0
        cmpi #8,r1
        blt .plain
        xori #$1000,r0
.plain: mvo@ r0,r4
        incr r1
        cmpi #16,r1
        bneq .colour
        mvii #$2811,r0          ; and the stack's others, under triangles
        mvo@ r0,r4
        mvo@ r0,r4
        mvo@ r0,r4
        mvo@ r0,r4
        mvii #20,r1
        mvii #$1000,r0
.square: mvo@ r0,r4
        addi #$25B,r0
        andi #$27FF,r0
        xori #$1000,r0
        decr r1
        bneq .square

; ---- the objects ----
        jsr r5,wait
        mvii #OBJECTS,r4
        clrr r5
.object: mvi@ r4,r0
        mvo@ r0,r5
        cmpi #$18,r5
        bneq .object

; ---- the sound ----
        mvii #SOUNDS,r4
.sound: mvi@ r4,r1              ; for how many frames
        tstr r1
        beq poll
.set:   mvi@ r4,r2
        cmpi #$FFFF,r2
        beq .hear
        mvi@ r4,r0
        mvo@ r0,r2
        b .set
.hear:  jsr r5,wait
        decr r1
        bneq .hear
        b .sound

; ---- the controllers and the keyboard ----
poll:   jsr r5,wait
        mvi $1FF,r0
        comr r0
        andi #$FF,r0
        mvii #HAND1,r3
        mvii #CARDS+160,r1
        mvii #TEXT+96,r2
        jsr r5,note
        mvi HAND1,r0
        cmpi #$28,r0
        bneq .other
        mvo r0,$21              ; foreground and background
.other: mvi $1FE,r0
        comr r0
        andi #$FF,r0
        mvii #HAND2,r3
        mvii #CARDS+180,r1
        mvii #TEXT+120,r2
        jsr r5,note

        clrr r1                 ; the line
        mvii #1,r2
.line:  movr r2,r0
        comr r0
        mvo r0,ECS+14
        mvi ECS+15,r0
        comr r0
        andi #$FF,r0
        bneq .key
        incr r1
        sll r2
        cmpi #$80,r2
        bneq .line
        clrr r0
        b .say
.key:   sll r1,2
        sll r1,2
        clrr r2
.bit:   incr r2
        slr r0
        bneq .bit
        decr r2
        addr r2,r1
        movr r1,r0
        xori #$80,r0            ; so that the first key isn't nothing
.say:   mvii #KEYS,r3
        mvii #CARDS+200,r1
        mvii #TEXT+144,r2
        jsr r5,note
        b poll

; A code R0 for the watcher at R3: if it is new and not nothing, its two digits after the others at R1 and R2.
note:   pshr r5
        cmp@ r3,r0
        beq .same
        mvo@ r0,r3
        tstr r0
        beq .same
        incr r3
        mvi@ r3,r4
        cmpi #6,r4
        bge .same
        addr r4,r1
        addr r4,r1
        addr r4,r1
        addr r4,r2
        addr r4,r2
        addr r4,r2
        incr r4
        mvo@ r4,r3
        movr r0,r3
        slr r0,2
        slr r0,2
        jsr r5,.digit
        movr r3,r0
        jsr r5,.digit
.same:  pulr pc
.digit: andi #15,r0
        addi #DIGITS,r0
        movr r0,r4
        mvi@ r4,r0
        mvo@ r0,r2
        incr r2
        subi #32,r0
        sll r0,2
        sll r0
        xori #WHITE,r0
        mvo@ r0,r1
        incr r1
        jr r5

; The next frame.
wait:   mvi FRAMES,r0
.same:  cmp FRAMES,r0
        beq .same
        jr r5

; The words after the call: a card, a place in the 8-bit RAM, and letters up to a zero.
say:    mvi@ r5,r1
        mvi@ r5,r2
.next:  mvi@ r5,r0
        tstr r0
        beq .done
        mvo@ r0,r2
        incr r2
        subi #32,r0
        sll r0,2
        sll r0
        xori #WHITE,r0
        mvo@ r0,r1
        incr r1
        b .next
.done:  jr r5

DIGITS: db "0123456789ABCDEF"
; Across, down, and what they look like.
OBJECTS: dw $30C,$710,$330,$340,$750,$280,$390,$39C
        dw $028,$128,$268,$3A8,$C28,$428,$868,$03C
        dw $812,$1812,$0815,$0909,$2813,$1810,$1816,$2A12
; Frames, then registers and their values up to a -1.
SOUNDS: dw 8,SOUND+8,$3E,SOUND,254,SOUND+4,0,SOUND+11,15,-1
        dw 8,SOUND+8,$3D,SOUND+1,170,SOUND+5,1,SOUND+12,13,-1
        dw 8,SOUND+8,$3B,SOUND+2,85,SOUND+6,0,SOUND+13,15,-1
        dw 8,SOUND+8,$37,SOUND+9,8,-1
        dw 8,SOUND+8,$3E,SOUND+3,0,SOUND+7,4,SOUND+11,$30,SOUND+10,10,-1
        dw 8,SOUND+11,$20,-1
        dw 8,SOUND+11,$10,-1
        dw 1,SOUND+8,$3F,SOUND+11,0,SOUND+12,0,SOUND+13,0,-1
        dw 0

        ds $1FF0-$,0
        j say                   ; for the cartridge
