; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the TI-99/2: four ROMs of 8K, of which the first version of the machine has three. It tests the processor's
; own memory and what is outside, looks into the other ROMs, tries the decrementer, counts the loops of a frame with rows of text that end
; early, with full ones and with the picture off, has a word with the disk drive over the Hexbus (drive.asm), moves the recorder's
; line, shows the picture's colours, and then the keyboard.
        cpu tms9900
FLAGS   equ $1EE0               ; the processor's own bits on the serial bus: 0 counts events, 1 the decrementer on
WS      equ $F000
WSINT   equ $F020
WSDEC   equ $F040
TICKS   equ $F060
FRAMES  equ $F062
LOOP    equ $F070               ; a copy of the counting loop
STACK   equ $F0F0
CELLS   equ $EC00
COLOURS equ $EF00
KEYS    equ $E000               ; on the serial bus: 6 rows to write and 8 keys to read; its bit 0 is also the page at 4000h
PICTURE equ 7
BUS     equ $E800               ; four bits of data, and these
SHAKE   equ 4
TALK    equ 5
CAUGHT  equ 6                   ; the handshake has gone and come back
TAPE    equ 7

        org 0
        dwbe WS, start
        dwbe WSINT, start
        dwbe WSINT, start
        dwbe WSDEC, .tick
        dwbe WSINT, .frame
.tick:  inc @TICKS
        rtwp
.frame: inc @FRAMES
        rtwp

start:  limi 0
        bl @ownmemory
        li r10,STACK
        mov r5,r8
        li r1,$E000             ; the 4K
        li r4,$F000
        clr r5
        bl @ramtest
        mov r5,r6
        li r0,$0200             ; black on white, and the border white
        movb r0,@COLOURS
        li r12,KEYS
        sbo PICTURE
        li r0,$7F7F             ; the character that ends a row
        li r1,CELLS
.clear: mov r0,*r1+
        ci r1,COLOURS
        jne .clear

        li r1,t_title
        bl @lineat
        li r1,t_own
        bl @lineat
        mov r8,r5
        bl @verdict
        li r1,t_ram
        bl @lineat
        mov r6,r5
        bl @verdict

        li r1,t_card
        bl @lineat
        li r0,$5AC3
        mov r0,@$6000
        c @$6000,r0
        jeq .card
        li r1,t_none
        bl @print
        jmp .roms
.card:  clr r5
        li r1,$6000
        li r4,$E000
        bl @ramtest
        bl @verdict

.roms:  li r1,t_roms            ; the first word of each
        bl @lineat
        mov @$2000,r0
        bl @hexspace
        li r12,KEYS
        sbz 0
        mov @$4000,r0
        bl @hexspace
        li r12,KEYS
        sbo 0
        mov @$4000,r0
        bl @hexspace

        li r1,t_timer
        bl @lineat
        li r7,1000
        bl @decrementer

        li r1,t_loops           ; on this screen, on a full one and on none
        bl @lineat
        bl @count
        mov r3,r0
        bl @hexspace
        li r0,$2020             ; the lower half of the screen is full now
        li r1,CELLS+384
.fill:  mov r0,*r1+
        ci r1,COLOURS
        jne .fill
        bl @count
        mov r3,r0
        bl @hexspace
        li r12,KEYS
        sbz PICTURE
        bl @count
        li r12,KEYS
        sbo PICTURE
        mov r3,r0
        bl @hexspace

; ---- the Hexbus: two bytes to device 65h, and its answer ----
        li r1,t_hexbus
        bl @lineat
        li r12,BUS
        sbo SHAKE
        sbz TALK
        li r1,$6500
        bl @send
        jeq .nobody
        li r1,$3C00
        bl @send
        jeq .nobody
        sbo SHAKE
        bl @half                ; the lower half first
        jeq .nobody
        srl r5,8
        mov r5,r4
        bl @half
        jeq .nobody
        srl r5,4
        soc r5,r4
        swpb r4
        mov r4,r0
        bl @hexbyte
        jmp .ended
.nobody: li r1,t_none
        bl @print
.ended: li r12,BUS
        sbo TALK

        li r1,t_tape
        bl @lineat
        li r12,BUS
        li r3,100
.wave:  sbo TAPE
        li r2,60
.high:  dec r2
        jne .high
        sbz TAPE
        li r2,60
.low:   dec r2
        jne .low
        dec r3
        jne .wave
        li r1,t_good
        bl @print

        clr r8                  ; the eight colours, a while each
.colour: movb r8,@COLOURS
        li r3,6
        bl @wait
        ai r8,$0100
        ci r8,$0800
        jne .colour
        li r0,$0200
        movb r0,@COLOURS

; ---- what is pressed, for ever ----
        li r1,t_keys
        bl @lineat
.again: li r1,t_matrix
        bl @lineat
        li r7,$FE00             ; a 0 for the row that is looked at
        li r8,6
.row:   li r12,KEYS
        ldcr r7,6
        clr r0
        stcr r0,8
        inv r0
        bl @hexbyte
        bl @space
        sla r7,1
        ai r7,$0100
        dec r8
        jne .row
        bl @nextframe
        jmp .again

; R1's upper byte to the Hexbus, its lower half first. Equal if nobody lets go of the handshake.
send:   mov r11,r9
        mov r1,r5               ; the lower half of a register's upper byte is what goes
        bl @sendhalf
        jeq .end
        mov r1,r5
        srl r5,4
        bl @sendhalf
.end:   b *r9
sendhalf: li r3,20000
        sbo SHAKE
.busy:  tb SHAKE
        jeq .free
        dec r3
        jne .busy
        rt
.free:  ldcr r5,4
        sbz SHAKE
        c r3,@zero              ; not equal
        rt
; a half byte into R5. Equal if none came.
half:   li r3,20000
.look:  tb SHAKE
        jeq .none
        tb CAUGHT
        jeq .came
.none:  dec r3
        jne .look
        rt
.came:  sbz SHAKE
        clr r5
        stcr r5,4
        sbo SHAKE
        c r3,@zero
        rt
zero:   dwbe 0

nextframe: li r3,1
; the ends of R3 frames; one that ended before is taken first
wait:   limi 4
        nop
        clr @FRAMES
.look:  c @FRAMES,r3
        jne .look
        limi 0
        rt
; how many turns a frame has, in R3
count:  limi 4
        nop
        clr @FRAMES
.before: mov @FRAMES,r0
        jeq .before
        clr @FRAMES
        clr r3
.loop:  inc r3
        mov @FRAMES,r0
        jeq .loop
        limi 0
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

; ---- words into the picture's memory, at R13 ----
; R1: a place and a text
lineat: mov *r1+,r13
        ai r13,CELLS
; R1: a text up to a 0
print:  movb *r1+,r0
        jeq .end
        movb r0,*r13+
        jmp print
.end:   rt
; R0 in hexadecimal; uses R1 and R2
hexword: li r2,4
.digit: src r0,12
        mov r0,r1
        andi r1,$000F
        ai r1,$0030
        ci r1,$003A
        jl .put
        ai r1,7
.put:   swpb r1
        movb r1,*r13+
        dec r2
        jne .digit
        rt
; its high byte
hexbyte: li r2,2
        jmp hexword.digit
; R0 in hexadecimal and a space
hexspace: dect r10
        mov r11,*r10
        bl @hexword
        mov *r10+,r11
space:  li r0,$2000
        movb r0,*r13+
        rt
; R5 is 0: GOOD, otherwise FAULT and how many
verdict: mov r5,r5
        jne .fault
        li r1,t_good
        jmp print
.fault: li r1,t_fault
        dect r10
        mov r11,*r10
        bl @print
        mov r5,r0
        mov *r10+,r11
        jmp hexword
t_good: db "GOOD",0
t_fault: db "FAULT ",0
t_none: db "NONE",0
        align 2
        include "../common/tms9995_own.asm"

t_title: dwbe 32
        db "  VITRINE TEST ROM - TI-99/2",0
        align 2
t_own: dwbe 96
        db "  FAST MEMORY  ",0
        align 2
t_ram: dwbe 128
        db "  MAIN MEMORY  ",0
        align 2
t_card: dwbe 160
        db "  32K CARD     ",0
        align 2
t_roms: dwbe 192
        db "  ROMS         ",0
        align 2
t_timer: dwbe 224
        db "  TIMER        ",0
        align 2
t_loops: dwbe 256
        db "  LOOPS        ",0
        align 2
t_hexbus: dwbe 288
        db "  HEXBUS       ",0
        align 2
t_tape: dwbe 320
        db "  TAPE         ",0
        align 2
t_keys: dwbe 512
        db "  KEYS",0
        align 2
t_matrix: dwbe 546
        db 0
        ds $1D00-$,$FF
        font 8                  ; from the space on
        ds $2000-$,$FF
        dwbe $9921
        ds $4000-$,$11
        dwbe $9922
        ds $6000-$,$22
        dwbe $9923              ; the page behind it
        ds $8000-$,$33
