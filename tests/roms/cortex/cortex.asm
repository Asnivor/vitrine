; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Powertran Cortex: 8K in the first of its sockets, with another number in each of the others. It
; tests the processor's own memory, the RAM with the 32K under the ROM, and the video chip's, counts the loops of a frame, tries
; the decrementer and the video chip's interrupt, prints, sends its cassette UART's tones, rings the bell, goes through the
; picture's modes, and then shows each key's code.
        cpu tms9900
VDATA   equ $F120
VCTRL   equ $F121
VREAD   equ VDATA
VSTATUS equ VCTRL
CELLS   equ $1800
CONTROL equ 0                   ; the serial bus: 1 keys on, 5 the ROM off, 6 the bell; to read, 5 no key, 6 no video interrupt
TAPE    equ $0180               ; the cassette's TMS9902, twice its bit's number
PARALLEL equ $0800
RAM     equ $8000

        org 0
        include "../common/tms9995.asm"

start:  limi 0
        li r10,STACK
        bl @ownmemory
        mov r5,r7
        bl @videotest
        mov r5,r8
        bl @videostart

        li r1,t_title
        bl @lineat
        li r1,t_own
        bl @lineat
        mov r7,r5
        bl @verdict
        li r1,t_video
        bl @lineat
        mov r8,r5
        bl @verdict

        li r1,t_ram
        bl @lineat
        clr r5
        li r1,RAM
        li r4,$F000
        bl @ramtest
        bl @verdict
        li r1,t_under
        bl @lineat
        li r1,ramtest           ; a copy of the test, which turns the ROM off for its turn
        li r2,RAM
.copy:  mov *r1+,*r2+
        ci r1,ramtest_end
        jne .copy
        clr r5
        clr r1
        li r4,$8000
        li r12,CONTROL
        bl @RAM+hidden-ramtest
        bl @verdict

        li r1,t_loops           ; from the ROM, in the processor's own memory, and in RAM
        bl @lineat
        bl @count
        mov r3,r0
        bl @hexspace
        li r2,LOOP
        bl @countat
        li r2,RAM
        bl @countat

        li r1,t_timer
        bl @lineat
        li r7,750               ; a thousand times a second
        bl @decrementer

        li r1,$E081             ; the video chip's register 1, now with its interrupt
        bl @register
        clr @TICKS
        limi 1
        li r3,10
.frames: li r2,16000
.apart: dec r2
        jne .apart
        dec r3
        jne .frames
        limi 0
        li r1,$C081
        bl @register
        li r1,t_interrupts      ; the chip's registers go through its address, so a place is set after them
        bl @lineat
        mov @TICKS,r0
        bl @hexspace

        li r1,t_roms
        bl @lineat
        mov @$2000,r0
        bl @hexspace
        mov @$4000,r0
        bl @hexspace

        li r1,t_print
        bl @lineat
        li r1,t_title+2
.letter: movb *r1+,r0
        jeq .printed
        bl @printer
        jmp .letter
.printed: li r0,$0D00
        bl @printer
        li r0,$0A00
        bl @printer
        li r1,t_good
        bl @print

; ---- the cassette's UART: 8 bits, about 300 a second, its request to send the motor's; and the bell, which has its tone ----
        li r1,t_tape
        bl @lineat
        li r12,TAPE
        sbo 31
        li r1,$8300
        ldcr r1,8               ; the format, with a clock a third of the processor's
        sbz 13                  ; no interval timer
        li r1,$04D0
        ldcr r1,12              ; both rates
        sbo 16
        li r12,CONTROL
        sbo 6
        li r4,$5500
        li r3,20
.byte:  li r12,TAPE
.busy:  tb 22
        jne .busy
        ldcr r4,8
        ai r4,$1300
        dec r3
        jne .byte
        li r12,TAPE
        sbz 16
        li r12,CONTROL
        sbz 6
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

; ---- each key's code, for ever, on three rows ----
        li r1,t_keys
        bl @lineat
        li r12,CONTROL
        sbz 1
        sbo 1
        li r8,CELLS+416
.again: li r12,CONTROL
        tb 5
        jeq .none
        li r12,CONTROL+16
        clr r0
        stcr r0,8
        li r12,CONTROL
        sbz 1
        sbo 1
        mov r0,r4
        mov r8,r1
        bl @seek
        ai r8,2
        ci r8,CELLS+608
        jne .room
        li r8,CELLS+416
.room:  mov r4,r0
        bl @hexbyte
.none:  bl @nextframe
        jmp .again

video:  movb @VSTATUS,r0
        inc @TICKS
        rtwp
; R1's bytes to the video chip: a value and a register
register: movb r1,@VCTRL
        swpb r1
        movb r1,@VCTRL
        rt
; R0's high byte
printer: li r12,PARALLEL
        ldcr r0,8
        sbz 8
        sbo 8
        rt

; the RAM from R1 to R4, with the faults added to R5. It can be moved.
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
; the same with the ROM off
hidden: sbo 5
        mov r11,r9
        bl @RAM
        sbz 5
        b *r9
ramtest_end:
        include "../common/text9900.asm"
        include "../common/tms9918_9900.asm"

t_title: dwbe 0
        db "VITRINE TEST ROM - CORTEX",0
        align 2
t_own:  dwbe 64
        db "OWN MEMORY   ",0
        align 2
t_video: dwbe 96
        db "VIDEO MEMORY ",0
        align 2
t_ram:  dwbe 128
        db "RAM          ",0
        align 2
t_under: dwbe 160
        db "UNDER THE ROM ",0
        align 2
t_loops: dwbe 192
        db "LOOPS        ",0
        align 2
t_timer: dwbe 224
        db "DECREMENTER  ",0
        align 2
t_interrupts: dwbe 256
        db "INTERRUPTS   ",0
        align 2
t_roms: dwbe 288
        db "OTHER ROMS   ",0
        align 2
t_print: dwbe 320
        db "PRINTER      ",0
        align 2
t_tape: dwbe 352
        db "TAPE         ",0
        align 2
t_sprites: dwbe 40
        db "SPRITES ",0
        align 2
t_keys: dwbe 384
        db "KEYS",0
        align 2
letters: font 8
        ds $2000-$,$FF
        dwbe $2222              ; the second socket's, and the third's
        ds $4000-$,$22
        dwbe $3333
        ds $6000-$,$33
