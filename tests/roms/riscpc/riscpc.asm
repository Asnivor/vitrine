; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Risc PC and the A7000s: 16K, cut into two halves that take the place of the two chips of
; RISC OS. It shows a pattern in each of the six depths of colour, plays three tones on each kind of sound, and then
; writes what it found, of which TEXT in the main memory has the letters:
;   MACHINE   the processor's and the controller's own numbers
;   DRAM      its first 256K tested before there is a stack, and how many MB there are, in hexadecimal
;   VRAM      the same of its first 64K, and how many blocks of 256K there are
;   LOOPS     counted between two of timer 0's interrupts, 10 ms apart: without the cache and with it
;   TRAPS     a software interrupt, an undefined instruction and an address that the translation table doesn't have
;   KEYS      every byte from the keyboard: AA when it is ready, FA twice for its lamps' command, then the keys' codes
;   BUTTONS   the mouse's that have been seen down
; LOOPCOUNT goes up all the time that it then waits for keys.
        cpu arm
IOMD    equ $03200000
VIDC    equ $03400000
BUTTONS equ $03210000
VRAM    equ $02000000
DRAM    equ $10000000

; variables, at the start of the DRAM
TICKS   equ 0                   ; of timer 0
FRAMES  equ 4
ABORTS  equ 8                   ; where the last one came from
SCREEN  equ 12                  ; the text's picture
SCRCTL  equ 16                  ; and the video DMA's control for it
KEYPOS  equ 20                  ; where in TEXT the next key goes
MOUSE   equ 24
LAMPS   equ 28                  ; how far the lamps' command is
LOOPCOUNT equ 32

TEXT    equ DRAM+$2000          ; 30 rows of 80
TABLE   equ DRAM+$4000
SOUND   equ DRAM+$10000         ; two pages
STACK   equ DRAM+$21000
IRQSTACK equ DRAM+$22000
POINTER equ DRAM+$22000
PATTERN equ DRAM+$40000
DRAWN   equ DRAM+$80000         ; the text's picture on a machine without VRAM

        org 0
        ldr pc,[pc,#24]         ; the ROM's first instruction, by which the core knows two halves from two lanes
        b undefined
        b software
        b stuck
        b abort
        b stuck
        b irq
        b stuck
        word start

undefined:
        mov r12,#$A5
        movs pc,lr
software:
        mov r11,#$5A
        movs pc,lr
stuck:  b stuck
abort:  str lr,[sp,#ABORTS]     ; this mode's R13 is DRAM
        subs pc,lr,#4           ; on with the next instruction

irq:    sub lr,lr,#4
        push r0,r1,r2,r3,lr
        ldi r1,IOMD
        mov r3,#DRAM
        ldr r0,[r1,#$14]
        tst r0,#$20
        beq .frame
        mov r2,#$20
        str r2,[r1,#$14]
        ldr r2,[r3,#TICKS]
        add r2,r2,#1
        str r2,[r3,#TICKS]
.frame: tst r0,#8
        beq .sound
        mov r2,#8
        str r2,[r1,#$14]
        ldr r2,[r3,#FRAMES]
        add r2,r2,#1
        str r2,[r3,#FRAMES]
.sound: ldr r0,[r1,#$1F4]
        tst r0,#$10
        beq .done
        ldr r0,[r1,#$194]       ; the buffer that isn't playing wants its address; after an overrun, the one that is
        tst r0,#4
        and r0,r0,#1
        eoreq r0,r0,#1
        add r2,r1,r0,lsl #3
        mov r0,r0,lsl #12
        add r0,r0,#DRAM
        add r0,r0,#SOUND-DRAM
        str r0,[r2,#$180]
        mov r0,#$FF0
        str r0,[r2,#$184]
.done:  pop r0,r1,r2,r3,lr
        movs pc,lr

; ---- memory, before there is a stack: R9 to R11 have the results ----
start:  mov r0,#$30             ; 32-bit programs and data
        mcr p15,0,r0,c1,c0,0
        mov r0,#$D3
        msr cpsr,r0
        ldi r1,IOMD
        mov r0,#0
        str r0,[r1,#$18]        ; no interrupts
        str r0,[r1,#$28]
        str r0,[r1,#$38]
        str r0,[r1,#$1F8]
        mov r0,#8               ; the keyboard's port can start
        str r0,[r1,#$08]
        str r0,[r1,#$AC]

        mov r0,#DRAM            ; from the top down each MB gets its number, so that where one shows again it has the lowest
        mov r1,#255
.mark:  add r2,r0,r1,lsl #20
        str r1,[r2]
        subs r1,r1,#1
        bpl .mark
        mov r10,#0
        mov r1,#0
.count: add r2,r0,r1,lsl #20
        ldr r3,[r2]
        cmp r3,r1
        bne .next
        mvn r4,r1
        str r4,[r2]
        ldr r3,[r2]
        cmp r3,r4
        addeq r10,r10,#1
.next:  add r1,r1,#1
        cmp r1,#256
        bne .count

        mov r0,#VRAM            ; and the same for each 256K here
        mov r1,#63
.vmark: add r2,r0,r1,lsl #18
        str r1,[r2]
        subs r1,r1,#1
        bpl .vmark
        mov r9,#0
        mov r1,#0
.vcount: add r2,r0,r1,lsl #18
        ldr r3,[r2]
        cmp r3,r1
        bne .vnext
        mvn r4,r1
        str r4,[r2]
        ldr r3,[r2]
        cmp r3,r4
        addeq r9,r9,#1
.vnext: add r1,r1,#1
        cmp r1,#64
        bne .vcount

        mov r11,#0
        mov r0,#DRAM
        add r1,r0,#$40000
        mov r2,#1
        bl memtest
        cmp r9,#0
        beq .tested
        mov r0,#VRAM
        add r1,r0,#$10000
        mov r2,#2
        bl memtest
.tested:
        mov r0,#$D2             ; the interrupts' stack, and the aborts' way to the variables
        msr cpsr,r0
        ldi sp,IRQSTACK
        mov r0,#$D7
        msr cpsr,r0
        mov sp,#DRAM
        mov r0,#$D3
        msr cpsr,r0
        ldi sp,STACK

        mov r0,#DRAM
        mov r1,#0
        mov r2,#0
.clear: str r1,[r0,r2]
        add r2,r2,#4
        cmp r2,#64
        bne .clear
        ldi r0,TEXT
        ldi r1,$20202020
        ldi r2,TEXT+80*30
.spaces: str r1,[r0],#4
        cmp r0,r2
        bne .spaces

        ldi r8,TEXT+80*1+2      ; R8 is where the next letter goes
        ldi r0,t_title
        bl print
        ldi r8,TEXT+80*3+2
        ldi r0,t_machine
        bl print
        mrc p15,0,r0,c0,c0,0
        mov r1,#8
        bl hex
        mov r0,#' '
        strb r0,[r8],#1
        bl machine
        mov r1,#4
        bl hex
        ldi r8,TEXT+80*5+2
        ldi r0,t_dram
        bl print
        and r0,r11,#1
        bl verdict
        ldi r0,t_mb
        bl print
        mov r0,r10
        mov r1,#3
        bl hex
        ldi r8,TEXT+80*6+2
        ldi r0,t_vram
        bl print
        and r0,r11,#2
        cmp r9,#0
        beq .none
        bl verdict
        ldi r0,t_blocks
        bl print
        mov r0,r9
        mov r1,#3
        bl hex
        mov r0,#VRAM
        mov r1,#$21             ; VRAM, 256 bytes at a time
        b .place
.none:  ldi r0,t_none
        bl print
        ldi r0,DRAWN
        mov r1,#$70
.place: mov r2,#DRAM
        str r0,[r2,#SCREEN]
        str r1,[r2,#SCRCTL]

; ---- the picture's timing, and timer 0 ----
        bl machine
        ldi r1,VIDC
        ldi r2,$D4E7
        cmp r0,r2
        ldi r0,$D0001413        ; 24 MHz x 21/20
        ldi r2,$D0000A0D        ; 32 MHz x 11/14
        movne r0,r2
        str r0,[r1]
        ldi r2,v_table
.vidc:  ldr r0,[r2],#4
        cmp r0,#0
        strne r0,[r1]
        bne .vidc
        ldi r1,IOMD
        mov r0,#lo(19999)
        str r0,[r1,#$40]
        mov r0,#hi(19999)
        str r0,[r1,#$44]
        str r0,[r1,#$48]        ; go
        mov r0,#$7F
        str r0,[r1,#$14]        ; what is past is forgotten
        mov r0,#$28             ; the timer and the flyback
        str r0,[r1,#$18]
        mov r0,#$53
        msr cpsr,r0
        ldi r8,TEXT+80*7+2
        ldi r0,t_loops
        bl print
        bl loops
        mov r1,#6
        bl hex

; ---- the translation table: every MB where it is, with the ROM and the DRAM cached ----
        ldi r0,TABLE
        mov r1,#0
.entry: mov r2,r1,lsl #20
        orr r2,r2,#$C00
        orr r2,r2,#$12
        cmp r1,#16
        orrcc r2,r2,#8
        and r3,r1,#$F00
        cmp r3,#$100
        orreq r2,r2,#$C
        cmp r1,#$700            ; but this one
        moveq r2,#0
        str r2,[r0],#4
        add r1,r1,#1
        cmp r1,#4096
        bne .entry
        ldi r0,TABLE
        mcr p15,0,r0,c2,c0,0
        mov r0,#1
        mcr p15,0,r0,c3,c0,0
        mcr p15,0,r0,c5,c0,0    ; nothing is remembered from before
        mcr p15,0,r0,c7,c0,0
        mov r0,#$7D             ; on, with alignment checked, the cache and the write buffer
        mcr p15,0,r0,c1,c0,0
        nop
        nop
        ldi r0,t_cached
        bl print
        bl loops
        mov r1,#6
        bl hex

        ldi r8,TEXT+80*8+2
        ldi r0,t_traps
        bl print
        mov r11,#0
        mov r12,#0
        swi 0
        word $E6000010          ; no instruction at all
        mov r0,#$70000000
        ldr r1,[r0]
        mrc p15,0,r2,c6,c0,0    ; the address that failed
        eor r2,r2,r0
        eor r11,r11,#$5A
        eor r12,r12,#$A5
        orr r2,r2,r11
        orr r2,r2,r12
        mov r3,#DRAM
        ldr r3,[r3,#ABORTS]
        cmp r3,#0
        moveq r2,#1
        mov r0,r2
        bl verdict

; ---- six depths of colour, 64 rows over and over. On a Risc PC every other one is in the VRAM ----
        mov r5,#0
.depth: ldi r4,PATTERN
        mov r7,#$70
        ands r0,r5,#1
        bne .there
        cmp r9,#0
        movne r4,#VRAM
        movne r7,#$21
.there: mov r0,r4
        mov r1,r5
        bl pattern
        mov r0,r5
        bl palette
        mov r0,#80*64           ; a depth's bytes
        mov r2,r0,lsl r5
        mov r0,r5
        mov r1,r4
        mov r3,r7
        bl mode
        mov r0,#6
        bl frames
        add r5,r5,#1
        cmp r5,#6
        bne .depth

; ---- the text's own mode: 16 colours, with the pointer ----
        ldi r0,POINTER
        mov r1,#0
        ldi r4,$55555555
.arrow: add r2,r1,#1            ; a triangle in its first colour, and stripes of the other two
        mov r2,r2,lsl #1
        mov r3,#1
        mov r3,r3,lsl r2
        sub r3,r3,#1
        and r3,r3,r4
        str r3,[r0],#4
        tst r1,#1
        mov r3,r4,lsl #1
        mvneq r3,#0
        str r3,[r0],#4
        add r1,r1,#1
        cmp r1,#16
        bne .arrow
        ldi r1,IOMD
        ldi r0,POINTER
        str r0,[r1,#$1C4]
        ldi r1,VIDC
        ldi r0,$860002AF        ; 560 across
        str r0,[r1]
        ldi r0,$960001B2        ; and 400 down
        str r0,[r1]
        ldi r0,$970001C2
        str r0,[r1]
        ldi r8,TEXT+80*10+2
        ldi r0,t_sound
        bl print
        bl show
        mov r0,#2
        bl palette
        mov r3,#DRAM
        ldr r1,[r3,#SCREEN]
        ldr r3,[r3,#SCRCTL]
        ldi r2,320*480
        mov r0,#2
        bl mode

; ---- sound: in the middle, to the left and to the right, first of 8 bits and then of 16 ----
        ldi r4,s_table
.tone:  ldi r1,VIDC
        ldr r0,[r4],#4
        cmp r0,#0
        beq .quiet
        str r0,[r1]             ; the rate
        ldr r0,[r4],#4
        str r0,[r1]             ; which kind
        ldr r0,[r4],#4
        mov r2,#8               ; the stereo position of all eight channels
.place8: str r0,[r1]
        add r0,r0,#$01000000
        subs r2,r2,#1
        bne .place8
        ldr r0,[r4],#4          ; half a period, in words, and what is in them
        ldr r1,[r4],#4
        ldr r2,[r4],#4
        bl wave
        ldi r1,IOMD
        mov r0,#$B0             ; from the start, 16 bytes at a time
        str r0,[r1,#$190]
        mov r0,#$10
        str r0,[r1,#$1F8]
        mov r0,#10
        bl ticks
        ldi r1,IOMD
        mov r0,#0
        str r0,[r1,#$1F8]
        str r0,[r1,#$190]
        mov r0,#2
        bl ticks
        b .tone
.quiet:
        ldi r8,TEXT+80*12+2
        ldi r0,t_keys
        bl print
        mov r3,#DRAM
        str r8,[r3,#KEYPOS]
        ldi r8,TEXT+80*14+2
        ldi r0,t_buttons
        bl print
        ldi r8,TEXT+80*16+2
        ldi r0,t_all
        bl print
        ldi r8,TEXT+80*28+2
        ldi r0,t_done
        bl print
        bl show

; ---- the keyboard and the mouse, for ever ----
        ldi r4,IOMD
        mov r5,#DRAM
keys:   ldr r0,[r5,#LOOPCOUNT]
        add r0,r0,#1
        str r0,[r5,#LOOPCOUNT]
        ldr r0,[r4,#$20]
        tst r0,#$80
        beq .mouse
        ldr r6,[r4,#$04]
        and r6,r6,#$FF
        cmp r6,#$AA             ; it is ready: light Caps Lock
        moveq r0,#$ED
        streq r0,[r4,#$04]
        cmp r6,#$FA
        bne .write
        ldr r0,[r5,#LAMPS]
        cmp r0,#0
        mov r0,#1
        str r0,[r5,#LAMPS]
        moveq r0,#4
        streq r0,[r4,#$04]
.write: ldr r8,[r5,#KEYPOS]
        ldi r0,TEXT+80*12+76
        cmp r8,r0
        bcs .mouse
        mov r0,r6
        mov r1,#2
        bl hex
        add r8,r8,#1
        str r8,[r5,#KEYPOS]
        mov r0,#12
        bl drawrow

.mouse: ldr r7,[r5,#MOUSE]
        bl machine
        ldi r1,$D4E7
        cmp r0,r1
        bne .serial
        ldi r0,BUTTONS          ; the Risc PC's: low for down, in bits 4 to 6
        ldr r0,[r0]
        mvn r0,r0
        mov r0,r0,lsr #4
        b .add
.serial: ldr r0,[r4,#$70]       ; the A7000s' is a PS/2 mouse
        tst r0,#1
        beq keys
        ldr r0,[r4,#$A8]
        and r0,r0,#$FF
        cmp r0,#$AA             ; it is ready: ask it to report
        moveq r0,#$F4
        streq r0,[r4,#$A8]
        beq keys
        cmp r0,#$FA
        beq keys
        tst r0,#8               ; the first byte of a report
        beq keys
.add:   and r0,r0,#7
        orr r0,r0,r7
        cmp r0,r7
        beq keys
        str r0,[r5,#MOUSE]
        ldi r8,TEXT+80*14+2+8
        mov r1,#1
        bl hex
        mov r0,#14
        bl drawrow
        b keys

; ---- the parts used above. They keep R4 to R11 ----
; R0 to R1, a fault being bit R2 of R11
memtest: ldi r3,$5A5AA5A5       ; each word is its address mixed, so that a stuck address line shows
        mov r4,r0
.fill:  eor r5,r4,r3
        str r5,[r4],#4
        cmp r4,r1
        bne .fill
        mov r4,r0
.check: eor r5,r4,r3
        ldr r6,[r4]
        cmp r6,r5
        orrne r11,r11,r2
        mvn r5,r5               ; then every bit the other way
        str r5,[r4]
        ldr r6,[r4],#4
        cmp r6,r5
        orrne r11,r11,r2
        cmp r4,r1
        bne .check
        mov pc,lr

; the controller's number: D4E7 is a Risc PC's, 5B98 an A7000's and AA7C an A7000+'s
machine: ldi r1,IOMD
        ldr r0,[r1,#$94]
        ldr r1,[r1,#$98]
        and r0,r0,#$FF
        and r1,r1,#$FF
        orr r0,r0,r1,lsl #8
        mov pc,lr

print:  ldrb r1,[r0],#1
        cmp r1,#0
        moveq pc,lr
        strb r1,[r8],#1
        b print

; R0 is 0 if all is well
verdict: ldi r1,t_good
        ldi r2,t_fault
        cmp r0,#0
        moveq r0,r1
        movne r0,r2
        b print

; the lowest R1 figures of R0
hex:    sub r1,r1,#1
        mov r2,r1,lsl #2
        mov r2,r0,lsr r2
        and r2,r2,#15
        cmp r2,#10
        addcc r2,r2,#'0'
        addcs r2,r2,#'A'-10
        strb r2,[r8],#1
        cmp r1,#0
        bne hex
        mov pc,lr

; how many times round between two ticks
loops:  mov r3,#DRAM
        ldr r1,[r3,#TICKS]
.sync:  ldr r2,[r3,#TICKS]
        cmp r2,r1
        beq .sync
        mov r0,#0
.loop:  add r0,r0,#1
        ldr r1,[r3,#TICKS]
        cmp r1,r2
        beq .loop
        mov pc,lr

; waits for R0 ticks, or R0 frames
ticks:  mov r3,#DRAM
        b waits
frames: mov r3,#DRAM+4
waits:  ldr r1,[r3]
        add r1,r1,r0
.wait:  ldr r2,[r3]
        cmp r2,r1
        bne .wait
        mov pc,lr

; shows R2 bytes from R1 on, at depth R0, with the DMA's control in R3
mode:   push r4,lr
        ldi r4,IOMD
        str r1,[r4,#$1DC]
        str r1,[r4,#$1D8]
        add r1,r1,r2
        tst r3,#$40
        subeq r1,r1,#256        ; the last transfer's address
        subne r1,r1,#16
        str r1,[r4,#$1D4]
        str r3,[r4,#$1E0]
        cmp r0,#5
        moveq r0,#6             ; 32 bits
        mov r0,r0,lsl #5
        orr r0,r0,#$E0000000
        ldi r4,VIDC
        str r0,[r4]
        pop r4,lr
        mov pc,lr

; the colours for depth R0: eight and their dark halves; a cube; or three ramps, which 16 and 32 bits go through
palette: push r4,r5,lr
        ldi r4,VIDC
        mov r1,#$10000000
        str r1,[r4]
        mov r1,#0
.colour: cmp r0,#3
        beq .cube
        bcs .ramp
        mov r3,#255
        tst r1,#8
        movne r3,#128
        mov r2,#0
        tst r1,#1
        orrne r2,r2,r3
        tst r1,#2
        orrne r2,r2,r3,lsl #8
        tst r1,#4
        orrne r2,r2,r3,lsl #16
        b .set
.cube:  mov r5,#36
        and r3,r1,#7
        mul r2,r3,r5
        mov r3,r1,lsr #3
        and r3,r3,#7
        mul lr,r3,r5
        orr r2,r2,lr,lsl #8
        mov r5,#85
        mov r3,r1,lsr #6
        mul lr,r3,r5
        orr r2,r2,lr,lsl #16
        b .set
.ramp:  orr r2,r1,r1,lsl #8
        orr r2,r2,r1,lsl #16
.set:   str r2,[r4]
        add r1,r1,#1
        cmp r1,#256
        bne .colour
        pop r4,r5,lr
        mov pc,lr

; 64 rows of 640 pixels at R0, of depth R1: bars that move down a step every 16 rows, or shades
pattern: push r4,r5,r6,r7,r8,r9,lr
        mov r2,#1
        mov r9,r2,lsl r1        ; a pixel's bits
        mov r8,r2,lsl r9
        sub r8,r8,#1            ; and its mask: 32 places to the left leave nothing
        mov r5,#0               ; the row
.row:   mov r4,#0               ; the column
        mov r6,#0               ; a word, and how many bits are in it
        mov r7,#0
.pixel: cmp r1,#3
        movcc r3,r4,lsr #5
        addcc r3,r3,r5,lsr #4
        moveq r3,r4,lsr #1
        addeq r3,r3,r5,lsl #1
        bls .pack
        cmp r1,#4
        moveq r3,r4,lsl #6
        orreq r3,r3,r5
        beq .pack
        mov r3,r4,lsr #2
        rsb r2,r3,#255
        orr r3,r3,r5,lsl #10
        orr r3,r3,r2,lsl #16
.pack:  and r3,r3,r8
        orr r6,r6,r3,lsl r7
        add r7,r7,r9
        cmp r7,#32
        streq r6,[r0],#4
        moveq r6,#0
        moveq r7,#0
        add r4,r4,#1
        cmp r4,#640
        bne .pixel
        add r5,r5,#1
        cmp r5,#64
        bne .row
        pop r4,r5,r6,r7,r8,r9,lr
        mov pc,lr

; fills both sound pages with R0 words of R1 and R0 of R2, in turn
wave:   push r4,r5,lr
        ldi r3,SOUND
        add r4,r3,#$2000
.half:  mov r5,r0
.word:  str r1,[r3],#4
        subs r5,r5,#1
        bne .word
        eor r1,r1,r2            ; change places
        eor r2,r2,r1
        eor r1,r1,r2
        cmp r3,r4
        bne .half
        pop r4,r5,lr
        mov pc,lr

; draws all of TEXT, or its row R0: letters 8 wide and 16 high, in colour 7
show:   push r4,lr
        mov r4,#0
.row:   mov r0,r4
        bl drawrow
        add r4,r4,#1
        cmp r4,#30
        bne .row
        pop r4,lr
        mov pc,lr

drawrow: push r4,r5,r6,r7,r9,r10,r11,lr
        add r0,r0,r0,lsl #2
        ldi r4,TEXT
        add r4,r4,r0,lsl #4
        mov r5,#DRAM
        ldr r5,[r5,#SCREEN]
        add r5,r5,r0,lsl #10
        ldi r9,font
        mov r6,#80
.letter: ldrb r7,[r4],#1
        sub r7,r7,#font_first
        cmp r7,#font_count
        movcs r7,#0
        add r7,r9,r7,lsl #3
        mov r10,r5
        mov r11,#8
.line:  ldrb r0,[r7],#1
        mov r1,#0
        mov r2,#8
.dot:   mov r1,r1,lsl #4        ; the leftmost dot is bit 7, and goes into the lowest four bits
        tst r0,#1
        orrne r1,r1,#7
        mov r0,r0,lsr #1
        subs r2,r2,#1
        bne .dot
        str r1,[r10]
        str r1,[r10,#320]
        add r10,r10,#640
        subs r11,r11,#1
        bne .line
        add r5,r5,#4
        subs r6,r6,#1
        bne .letter
        pop r4,r5,r6,r7,r9,r10,r11,lr
        mov pc,lr

; ---- tables ----
; 640 x 480 of 800 x 525 at about 25 MHz, with a border of eight
v_table:
        word $80000318          ; the line, 800 less 8
        word $81000058          ; its sync, 96 less 8
        word $8200007C          ; the border from 136, less 12
        word $8300007E          ; the picture from 144, less 18
        word $840002FE          ; to 784, less 18
        word $8500030C          ; the border to 792, less 12
        word $9000020B          ; the lines, 525 less 2
        word $91000001          ; two of sync
        word $9200001A          ; the border from 27
        word $93000022          ; the picture from 35
        word $94000202          ; to 515
        word $9500020A          ; the border to 523
        word $96000000          ; no pointer
        word $97000000
        word $40800000          ; the border, blue
        word $5000FFFF          ; the pointer: yellow, magenta and white
        word $60FF00FF
        word $70FFFFFF
        word $C0001000          ; the converters on
        word 0

; the rate, which kind of sound, the first channel's place, half a period in words, and its two halves
s_table:
        word $B0000004,$B1000004,$A0000004,64,$C0C0C0C0,$C1C1C1C1       ; 8 bits, 48 us a sample
        word $B0000004,$B1000004,$A0000001,32,$C0C0C0C0,$C1C1C1C1
        word $B0000004,$B1000004,$A0000007,16,$C0C0C0C0,$C1C1C1C1
        word $B0000002,$B1000002,$A0000004,64,$30003000,$D000D000       ; 16 bits, 44100 a second
        word $B0000002,$B1000002,$A0000004,32,$30000000,$D0000000
        word $B0000002,$B1000002,$A0000004,16,$00003000,$0000D000
        word 0

t_title: db "VITRINE TEST ROM - ACORN RISC PC AND A7000",0
t_machine: db "MACHINE ",0
t_dram: db "DRAM ",0
t_vram: db "VRAM ",0
t_mb:   db "  MB ",0
t_blocks: db "  BLOCKS ",0
t_none: db "NONE",0
t_loops: db "LOOPS IN 10 MS ",0
t_cached: db "  CACHED ",0
t_traps: db "TRAPS ",0
t_sound: db "SOUND: THREE TONES OF 8 BITS AND THREE OF 16",0
t_keys: db "KEYS ",0
t_buttons: db "BUTTONS 0",0
t_all:  db " ABCDEFGHIJKLMNOPQRSTUVWXYZ 0123456789 $+-./:",0
t_good: db "GOOD",0
t_fault: db "FAULT",0
t_done: db "DONE",0

        include "../common/font.asm"
