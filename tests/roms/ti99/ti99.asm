; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the TI-99/4A: 8K in the place of the console's two ROMs, the even bytes in one and the odd ones in the
; other. It tests the scratchpad, the video chip's memory and the 32K card, reads the three GROMs (grom.asm), counts the loops of a
; frame in each kind of memory, tries the TMS9901's timer and interrupt, the sound, the cassette's lines and the picture's modes,
; and then shows the keyboard's eight columns.
        cpu tms9900
VREAD   equ $8800
VSTATUS equ $8802
VDATA   equ $8C00
VCTRL   equ $8C02
SOUND   equ $8400
GROMREAD equ $9800
GROMADDRESS equ $9C02
CELLS   equ $1800
WS      equ $8300
WSINT   equ $8320
TICKS   equ $8340
LOOP    equ $8350
STACK   equ $83FE
KEYROWS equ 6                   ; the TMS9901's bits 3 to 10, twice their number
COLUMN  equ 36                  ; 18 to 20
TAPEMOTOR equ 22
TAPEOUT equ 25
CARD    equ $2000               ; 8K of the 32K card, and 24K at A000h

        org 0
        dwbe WS, start
        dwbe WSINT, level1
level1: movb @VSTATUS,r0
        clr r12
        sbo 3                   ; the timer's is answered by this
        inc @TICKS
        rtwp

start:  limi 0
        clr r5                  ; the scratchpad, but for this workspace
        li r1,WSINT
        li r4,$8400
        bl @ramtest
        li r10,STACK
        mov r5,r7
        bl @videotest
        mov r5,r8
        bl @videostart

        li r1,t_title
        bl @lineat
        li r1,t_pad
        bl @lineat
        mov r7,r5
        bl @verdict
        li r1,t_video
        bl @lineat
        mov r8,r5
        bl @verdict

        li r1,t_card
        bl @lineat
        li r0,$5AC3
        mov r0,@CARD
        c @CARD,r0
        jeq .card
        li r1,t_none
        bl @print
        jmp .groms
.card:  clr r5
        li r1,CARD
        li r4,$4000
        bl @ramtest
        li r1,$A000
        clr r4
        bl @ramtest
        bl @verdict

; ---- the GROMs: each one's first two bytes, and the address after them, which is one ahead ----
.groms: li r1,t_groms
        bl @lineat
        clr r7
.grom:  movb r7,@GROMADDRESS
        swpb r7
        movb r7,@GROMADDRESS
        swpb r7
        movb @GROMREAD,r0
        swpb r0
        movb @GROMREAD,r0
        swpb r0
        bl @hexword
        movb @GROMREAD+2,r0
        swpb r0
        movb @GROMREAD+2,r0
        swpb r0
        bl @hexspace
        ai r7,$2000
        ci r7,$6000
        jne .grom

        li r1,t_loops           ; from the ROM, the scratchpad and the card
        bl @lineat
        bl @count
        mov r3,r0
        bl @hexspace
        li r2,LOOP
        bl @countat
        li r0,$5AC3
        mov r0,@CARD+$100
        c @CARD+$100,r0
        jne .timer
        li r2,CARD
        bl @countat

; ---- the TMS9901: how far its timer counts in a frame, how often it interrupts in one, and the video chip ----
.timer: li r1,t_timer
        bl @lineat
        bl @nextframe
        clr r12
        sbo 0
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
        bl @hexspace
        sbo 0
        li r12,2
        li r1,47                ; a thousand times a second
        ldcr r1,14
        clr r12
        sbz 0
        sbo 3
        bl @nextframe
        clr @TICKS
        limi 1
        li r3,3000              ; about a frame
.turn:  dec r3
        jne .turn
        limi 0
        sbo 0                   ; and none from now on
        li r12,2
        clr r1
        ldcr r1,14
        clr r12
        sbz 0
        sbz 3
        mov @TICKS,r0
        bl @hexspace
        li r1,$E081             ; the video chip's register 1, now with its interrupt
        bl @register
        sbo 2
        clr @TICKS
        limi 1
        li r2,6
.turns: li r3,30000
.turn2: dec r3
        jne .turn2
        dec r2
        jne .turns
        limi 0
        sbz 2
        li r1,$C081
        bl @register
        li r1,t_video1
        bl @lineat
        mov @TICKS,r0
        bl @hexspace

        li r1,t_sound
        bl @lineat
        bl @tones
        clr r12                 ; the recorder's motor and the sound to it
        sbo TAPEMOTOR
        li r3,100
.wave:  sbo TAPEOUT
        li r2,60
.high:  dec r2
        jne .high
        sbz TAPEOUT
        li r2,60
.low:   dec r2
        jne .low
        dec r3
        jne .wave
        sbz TAPEMOTOR
        li r1,t_good
        bl @print

        bl @spritetest
        mov r0,r8
        li r1,t_sprites
        bl @lineat
        mov r8,r0
        bl @hexbyte
        li r3,20
        bl @wait
        bl @modes

; ---- what is pressed, for ever: six columns of keys and the two joysticks; ALPHA LOCK is the last ----
        li r1,t_keys
        bl @lineat
.again: li r1,t_matrix
        bl @lineat
        clr r7
.column: li r12,COLUMN
        ldcr r7,3
        li r12,KEYROWS
        clr r0
        stcr r0,8
        inv r0
        bl @hexbyte
        bl @space
        ai r7,$0100
        ci r7,$0800
        jne .column
        clr r12
        sbz 21
        clr r0
        tb 7
        jeq .up
        li r0,$FF00
.up:    sbo 21
        bl @hexbyte
        bl @nextframe
        jmp .again

; R1's bytes to the video chip: a value and a register
register: movb r1,@VCTRL
        swpb r1
        movb r1,@VCTRL
        rt
; the RAM from R1 to R4, with the faults added to R5
ramtest: mov r1,r6
        li r0,$A5C3
.fill:  mov r0,*r1+
        ai r0,$1D35
        c r1,r4
        jne .fill
        mov r6,r1
        li r0,$A5C3
.check: c *r1,r0
        jeq .right
        inc r5
.right: inv r0
        mov r0,*r1
        c *r1,r0
        jeq .right2
        inc r5
.right2: clr *r1+
        inv r0
        ai r0,$1D35
        c r1,r4
        jne .check
        rt
        include "../common/text9900.asm"
        include "../common/tms9918_9900.asm"
        include "../common/sn76489_9900.asm"

t_title: dwbe 0
        db "VITRINE TEST ROM - TI-99/4A",0
        align 2
t_pad:  dwbe 64
        db "SCRATCHPAD   ",0
        align 2
t_video: dwbe 96
        db "VIDEO MEMORY ",0
        align 2
t_card: dwbe 128
        db "32K CARD     ",0
        align 2
t_groms: dwbe 160
        db "GROMS",0
        align 2
t_loops: dwbe 192
        db "LOOPS        ",0
        align 2
t_timer: dwbe 224
        db "TIMER        ",0
        align 2
t_video1: dwbe 256
        db "INTERRUPTS   ",0
        align 2
t_sound: dwbe 288
        db "SOUND, TAPE  ",0
        align 2
t_sprites: dwbe 320
        db "SPRITES      ",0
        align 2
t_keys: dwbe 352
        db "KEYS",0
        align 2
t_matrix: dwbe 384
        db 0
t_none: db "NONE",0
        align 2
letters: font 8
        ds $2000-$,$FF
