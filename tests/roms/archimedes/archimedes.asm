; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our own ROM for the Archimedes family: 8K, over and over. It finds how much memory there is and tests it, the page table
; and what each mode of the processor may reach, shows a pattern in the four depths of colour, counts loops between two of
; timer 0's interrupts with and without the ARM3's cache, reads a word that our CMOS memory has and the clock, tries the
; controllers of the floppy and hard disks, plays three tones, and then shows every byte of the keyboard's and the A3010's joysticks. TEXT has the
; words, 80 to a row.
        cpu arm
RAM     equ $02000000           ; the memory itself, which only the supervisor may use
IOC     equ $03200000
VIDC    equ $03400000
MEMC    equ $03600000
CONTROL equ $036E0000
PAGES   equ $03800000
WD1772  equ $03310000
LATCHA  equ $03350040
LATCHB  equ $03350018
SUPERIO equ $03010000
HD63463 equ $032D0000
IDE     equ $030107C0           ; ports 1F0 to 1F7
IOEB    equ $03250000

TICKS   equ $40                 ; after the vectors, which are at the start of the memory
FRAMES  equ $44
ABORTS  equ $48
SIZE    equ $4C                 ; MEMC's control: how large a page is, and what is on
LOG     equ $50                 ; the keyboard's last sixteen bytes
VARS    equ RAM
TEXT    equ RAM+$2000
SOUND   equ RAM+$4000
POINTER equ RAM+$5000
STACK   equ RAM+$7000
IRQSTACK equ RAM+$7800
PATTERN equ RAM+$10000
SCREEN  equ RAM+$40000

        org $03800000
vectors: ldr pc,[pc,#24]
        ldr pc,[pc,#24]
        ldr pc,[pc,#24]
        ldr pc,[pc,#24]
        ldr pc,[pc,#24]
        ldr pc,[pc,#24]
        ldr pc,[pc,#24]
        ldr pc,[pc,#24]
        word start,undefined,software,abort,abort,abort,irq,irq

undefined: movs pc,lr           ; on with the next one: R0 stays as it was
software: orr lr,lr,#3          ; it only brings us back to the supervisor
        movs pc,lr
abort:  push r0,r1
        ldi r1,VARS
        ldr r0,[r1,#ABORTS]
        add r0,r0,#1
        str r0,[r1,#ABORTS]
        pop r0,r1
        subs pc,lr,#4
irq:    push r0,r1,r2
        ldi r1,VARS
        ldi r2,IOC
        ldrb r0,[r2,#$14]
        strb r0,[r2,#$14]
        tst r0,#$20
        ldrne r2,[r1,#TICKS]
        addne r2,r2,#1
        strne r2,[r1,#TICKS]
        tst r0,#8
        ldrne r2,[r1,#FRAMES]
        addne r2,r2,#1
        strne r2,[r1,#FRAMES]
        pop r0,r1,r2
        subs pc,lr,#4

; ---- how much memory: with pages of 32K some of the address lines do nothing on a smaller machine ----
start:  ldi r0,CONTROL+$5C      ; 32K, and ROMs of 325 ns
        str r0,[r0]
        ldi r0,RAM
        mov r1,#0
        str r1,[r0]
        mov r2,#$1000
        mov r3,#1
        str r3,[r0,r2]
        mov r2,#$100000
        mov r3,#2
        str r3,[r0,r2]
        mov r2,#$2000
        mov r3,#3
        str r3,[r0,r2]
        mov r10,#3              ; 4 MB, if all four are different
        mov r2,#$2000
        ldr r3,[r0]
        cmp r3,#3
        moveq r10,#2
        mov r2,#$100000
        ldr r3,[r0,r2]
        cmp r3,#2
        movne r10,#1
        mov r2,#$1000
        ldr r3,[r0,r2]
        cmp r3,#1
        movne r10,#0
        ldi r0,CONTROL+$50
        add r11,r0,r10,lsl #2
        str r0,[r11]

        ldi r0,RAM              ; each fifth word is its address mixed, and then the other way round
        mov r1,#$80000
        add r1,r0,r1,lsl r10
        ldi r3,$5A5AA5A5
        mov r12,#0
        mov r4,r0
.fill:  eor r5,r4,r3
        str r5,[r4],#20
        cmp r4,r1
        bcc .fill
        mov r4,r0
.check: eor r5,r4,r3
        ldr r6,[r4]
        cmp r6,r5
        addne r12,r12,#1
        mvn r5,r5
        str r5,[r4]
        ldr r6,[r4],#20
        cmp r6,r5
        addne r12,r12,#1
        cmp r4,r1
        bcc .check

        ldi r0,RAM              ; all of the low part clear, the vectors, and spaces
        mov r1,#0
        ldi r2,PATTERN
.clear: str r1,[r0],#4
        cmp r0,r2
        bne .clear
        ldi r0,RAM
        ldi r1,vectors
        mov r2,#16
.vector: ldr r3,[r1],#4
        str r3,[r0],#4
        subs r2,r2,#1
        bne .vector
        ldi r0,TEXT
        ldi r1,$20202020
        mov r2,#640
.space: str r1,[r0],#4
        subs r2,r2,#1
        bne .space
        ldi r0,VARS
        str r11,[r0,#SIZE]
        word $E33FF383          ; teqp pc,#$0C000002: the interrupts' own stack
        nop
        ldi sp,IRQSTACK
        word $E33FF3C3          ; teqp pc,#$0C000003
        nop
        ldi sp,STACK

; ---- the page table: 128 pages, one after the other ----
        mov r4,#0
.page:  mov r0,r4
        mov r1,r4
        mov r2,#0
        bl page
        add r4,r4,#1
        cmp r4,#128
        bne .page
        mov r4,#4               ; (the first few have what is in use)
        mov r6,#$1000
        add r7,r10,#12
        mov r9,#0
.mark:  mov r5,r4,lsl r7        ; a number at the end of each
        add r5,r5,#$FC0
        str r4,[r5]
        add r4,r4,#1
        cmp r4,#128
        bne .mark
        mov r4,#4
.marked: mov r5,r4,lsl r7
        add r5,r5,#$FC0
        ldr r0,[r5]
        cmp r0,r4
        addne r9,r9,#1
        add r4,r4,#1
        cmp r4,#128
        bne .marked

; ---- who may do what: a page for all, one that others may only read, and one that they may not ----
        mov r0,#100
        mov r1,#100
        mov r2,#1
        bl page
        mov r0,#101
        mov r1,#101
        mov r2,#2
        bl page
        mov r4,#100
        mov r4,r4,lsl r7
        mov r5,#101
        mov r5,r5,lsl r7
        mov r6,#99
        mov r6,r6,lsl r7
        ldi r8,VARS
        word $E33FF000          ; teqp pc,#0: an ordinary program
        nop
        str r4,[r6]
        ldr r0,[r6]
        ldr r0,[r4]
        str r0,[r4]             ; no
        ldr r0,[r5]             ; no
        str r0,[r5]             ; no
        ldr r0,[r8]             ; no
        swi 0
        nop
        ldr r0,[r8,#ABORTS]
        cmp r0,#4
        addne r9,r9,#1

; ---- interrupts, and the depths of colour ----
        ldi r4,IOC
        mov r0,#$FF
        strb r0,[r4]
        mov r0,#lo(19999)
        strb r0,[r4,#$40]
        mov r0,#hi(19999)
        strb r0,[r4,#$44]
        strb r0,[r4,#$48]
        mov r0,#1               ; the keyboard's clock
        strb r0,[r4,#$70]
        mov r0,#0
        strb r0,[r4,#$74]
        strb r0,[r4,#$78]
        mov r0,#0
        strb r0,[r4,#$28]
        strb r0,[r4,#$38]
        mov r0,#$7C
        strb r0,[r4,#$14]
        mov r0,#$28
        strb r0,[r4,#$18]
        ldi r0,timing
        ldi r1,VIDC
.vidc:  ldr r2,[r0],#4
        cmn r2,#1
        strne r2,[r1]
        bne .vidc
        word $E33FF3C1          ; teqp pc,#$04000003
        ldi r0,SCREEN           ; nothing to see there yet
        mov r1,#0
        ldi r2,SCREEN+$14000
.dark:  str r1,[r0],#4
        cmp r0,r2
        bne .dark
        mov r5,#0
.depth: mov r0,r5
        bl pattern
        mov r0,r5
        ldi r1,PATTERN
        mov r2,#20480
        mov r2,r2,lsl r5
        bl mode
        cmp r5,#0
        moveq r0,#40            ; the monitor takes half a second to find the picture
        movne r0,#8
        bl frames
        add r5,r5,#1
        cmp r5,#4
        bne .depth
        ldi r0,POINTER          ; an arrow of 32 by 32
        mov r1,#0
.arrow: mov r2,#2
        mov r2,r2,lsl r1
        sub r2,r2,#1
        ldi r3,$55555555
        and r3,r3,r2,lsl #1
        str r3,[r0],#4
        eor r3,r2,r3,lsl #1
        str r3,[r0],#4
        add r1,r1,#1
        cmp r1,#32
        bne .arrow
        ldi r0,MEMC+$60000+$5000/4
        str r0,[r0]
        mov r0,#2
        ldi r1,SCREEN
        ldi r2,320*256
        bl mode

        mov r0,#1
        ldi r1,t_title
        bl line
        mov r0,#3
        ldi r1,t_ram
        bl line
        mov r0,#512
        mov r0,r0,lsl r10
        mov r1,#4
        bl hex
        mov r0,r12
        bl verdict
        ldi r0,t_pages
        bl print
        mov r0,r9
        bl verdict

        mov r0,#4
        ldi r1,t_loops
        bl line
        bl loops
        mov r1,#5
        bl hex
        mov r0,#0
        mrc p15,0,r0,c0,c0,0    ; only an ARM3 answers
        cmp r0,#0
        beq .plain
        mov r4,r0
        ldi r0,t_arm3
        bl print
        mov r0,r4
        mov r1,#8
        bl hex
        ldi r0,t_cache
        bl print
        ldi r0,$F0FF0000        ; the memory and the ROM may be kept
        mcr p15,0,r0,c3,c0,0
        mcr p15,0,r0,c4,c0,0
        mov r0,#0
        mcr p15,0,r0,c5,c0,0
        mcr p15,0,r0,c1,c0,0
        mov r0,#3
        mcr p15,0,r0,c2,c0,0
        bl loops
        mov r1,#5
        bl hex
        mov r0,#0
        mcr p15,0,r0,c2,c0,0
        mcr p15,0,r0,c1,c0,0

; ---- the CMOS memory and its clock ----
.plain: mov r0,#5
        ldi r1,t_cmos
        bl line
        mov r4,#$40
.cmos:  mov r0,r4
        bl recall
        cmp r0,#$7F
        movcs r0,#'?'
        bl putc
        add r4,r4,#1
        cmp r4,#$48
        bne .cmos
        ldi r0,t_clock
        bl print
        mov r4,#4
.clock: mov r0,r4
        bl recall
        mov r1,#2
        bl hex
        subs r4,r4,#1
        bne .clock

; ---- the disk controller: a WD1772's track register, or the PC's kind ----
        mov r0,#6
        ldi r1,t_disk
        bl line
        ldi r4,IOEB
        ldrb r0,[r4,#$50]
        and r0,r0,#15
        cmp r0,#5
        beq .super
        ldi r4,LATCHB
        mov r0,#8
        strb r0,[r4]
        ldi r4,LATCHA
        mov r0,#$DE             ; the first drive, turning
        strb r0,[r4]
        ldi r4,WD1772
        mov r0,#$35
        strb r0,[r4,#4]
        mov r0,#5
        bl ticks
        ldrb r0,[r4,#4]
        cmp r0,#$35
        mov r0,#1
        moveq r0,#0
        bl verdict
        ldrb r0,[r4]
        mov r1,#2
        bl hex
        ldi r4,HD63463          ; the hard disks' controller answers an Abort: status 64, and 4 for why
        mov r0,#$F00000
        str r0,[r4]
        mov r0,#1
        bl ticks
        ldr r0,[r4,#$20]
        mov r0,r0,lsr #8
        and r0,r0,#$FF
        cmp r0,#$64
        bne .sound
        ldi r0,t_hard
        bl print
        ldr r0,[r4,#$24]
        mov r1,#2
        bl hex
        b .sound
.super: ldi r0,t_super
        bl print
        ldi r4,SUPERIO+$FC8
        mov r0,#$1C
        strb r0,[r4]
        mov r0,#5
        bl ticks
        ldrb r0,[r4,#8]
        mov r1,#2
        bl hex
        ldi r0,t_ide
        bl print
        ldi r4,IDE
        mov r0,#$A0             ; its first drive, which isn't there
        strb r0,[r4,#6*4]
        ldrb r0,[r4,#7*4]
        mov r1,#2
        bl hex

; ---- three tones: in the middle, on the left and on the right ----
.sound: mov r0,#7
        ldi r1,t_sound
        bl line
        ldi r1,VIDC
        ldi r0,$C000012F        ; 48 us a sample
        str r0,[r1]
        ldi r5,tones
.tone:  ldr r6,[r5],#4          ; the place, and half a period in words
        cmn r6,#1
        beq .silent
        and r0,r6,#7
        ldi r1,VIDC
        ldi r2,$60000000
        orr r0,r0,r2
        mov r2,#8
.place: str r0,[r1]
        add r0,r0,#$04000000
        subs r2,r2,#1
        bne .place
        mov r6,r6,lsr #8
        ldi r0,SOUND
        mov r1,#$1000
        ldi r2,$C0C0C0C0
        mov r3,r6
.wave:  str r2,[r0],#4
        subs r3,r3,#1
        eoreq r2,r2,#$01000000
        eoreq r2,r2,#$00010000
        eoreq r2,r2,#$00000100
        eoreq r2,r2,#$00000001
        moveq r3,r6
        subs r1,r1,#4
        bne .wave
        ldi r0,MEMC+$80000+$4000/4
        str r0,[r0]
        ldi r0,MEMC+$A0000+$4FF0/4
        str r0,[r0]
        ldi r0,MEMC+$C0000
        str r0,[r0]
        ldi r1,VARS
        ldr r0,[r1,#SIZE]
        orr r0,r0,#$800
        str r0,[r0]
        mov r0,#20
        bl ticks
        ldi r1,VARS
        ldr r0,[r1,#SIZE]
        str r0,[r0]
        mov r0,#3
        bl ticks
        b .tone
.silent: ldi r0,t_done
        bl print
        mov r0,#9
        ldi r1,t_ready
        bl line

; ---- the keyboard, for ever: it wants an answer to each byte ----
        ldi r4,IOC
        mov r5,#0               ; is this the second of two?
        mov r0,#$FF
        strb r0,[r4,#4]
keys:   mov r0,#11
        ldi r1,t_keys
        bl line
        ldi r6,VARS+LOG
        mov r7,#16
.show:  ldrb r0,[r6],#1
        mov r1,#2
        bl hex
        mov r0,#' '
        bl putc
        subs r7,r7,#1
        bne .show
        ldi r7,IOEB
.wait:  mov r0,#12
        ldi r1,t_sticks
        bl line
        ldrb r0,[r7,#$78]
        mov r1,#2
        bl hex
        mov r0,#' '
        bl putc
        ldrb r0,[r7,#$7C]
        mov r1,#2
        bl hex
        ldrb r0,[r4,#$20]
        tst r0,#$80
        beq .wait
        ldi r6,VARS+LOG
        mov r7,#15
.move:  ldrb r0,[r6,#1]
        strb r0,[r6],#1
        subs r7,r7,#1
        bne .move
        ldrb r0,[r4,#4]
        strb r0,[r6]
        cmp r0,#$FD
        bcc .code
        mov r5,#0
        cmp r0,#$FF
        moveq r0,#$FE
        beq .answer
        cmp r0,#$FE
        moveq r0,#$FD
        movne r0,#$33           ; the keys and the mouse may send
        b .answer
.code:  eors r5,r5,#1
        movne r0,#$3F
        moveq r0,#$33
.answer: strb r0,[r4,#4]
        b keys

; ---- the parts. They keep R4 to R12 ----
; page R0 of the program's memory goes to place R1, and R2 says who may use it
page:   push r4,r5,lr
        ldi r5,VARS
        ldr r5,[r5,#SIZE]
        mov r5,r5,lsr #2
        and r5,r5,#3
        add r5,r5,#12
        mov r3,r0,lsl r5
        mov r4,r3,lsr #23       ; the two highest lines go further down
        and r4,r4,#3
        bic r3,r3,#$01800000
        orr r3,r3,r4,lsl #10
        orr r3,r3,r2,lsl #8
        orr r3,r3,r1
        add r3,r3,#PAGES
        str r3,[r3]
        pop r4,r5,lr
        mov pc,lr

; shows R2 bytes from R1 on, at depth R0
mode:   push r4,lr
        ldi r3,RAM
        sub r1,r1,r3
        ldi r3,MEMC
        mov r4,r1,lsr #2
        add r4,r4,r3
        str r4,[r4]             ; where the picture begins, and where it goes on
        add r4,r4,#$20000
        str r4,[r4]
        add r1,r1,r2
        sub r1,r1,#16
        mov r4,r1,lsr #2
        add r4,r4,r3
        add r4,r4,#$40000
        str r4,[r4]
        ldi r3,depths
        add r3,r3,r0,lsl #3
        ldi r4,VIDC
        ldr r1,[r3],#4
        str r1,[r4]
        add r1,r1,#$04000000    ; the end of it
        add r1,r1,#320*$4000
        str r1,[r4]
        ldr r1,[r3]
        str r1,[r4]
        ldi r3,VARS
        ldr r4,[r3,#SIZE]
        orr r4,r4,#$400
        str r4,[r3,#SIZE]
        str r4,[r4]
        pop r4,lr
        mov pc,lr

; 256 rows of 640 dots of depth R0: bars that move by one every 16 rows
pattern: push r4,r5,r6,r7,r8,r9,lr
        mov r2,#1
        mov r9,r2,lsl r0        ; a dot's bits
        mov r8,r2,lsl r9
        sub r8,r8,#1
        ldi r1,PATTERN
        mov r5,#0
.row:   mov r4,#0
        mov r6,#0
        mov r7,#0
.dot:   cmp r0,#3
        mov r3,r4,lsr #4
        addne r3,r3,r5,lsr #4
        addeq r3,r3,r5,lsl #2
        and r3,r3,r8
        orr r6,r6,r3,lsl r7
        add r7,r7,r9
        cmp r7,#32
        streq r6,[r1],#4
        moveq r6,#0
        moveq r7,#0
        add r4,r4,#1
        cmp r4,#640
        bne .dot
        add r5,r5,#1
        cmp r5,#256
        bne .row
        pop r4,r5,r6,r7,r8,r9,lr
        mov pc,lr

; R1 at the start of row R0; R0 from there on
line:   push r4,lr
        ldi r8,TEXT+2
        add r2,r0,r0,lsl #2
        add r8,r8,r2,lsl #4     ; 80 letters
        ldi r3,SCREEN+8
        mov r2,r2,lsl #9        ; and 2560 bytes
        add r3,r3,r2
        ldi r2,VARS
        str r3,[r2,#$60]
        mov r0,r1
        pop r4,lr
print:  push r4,lr
        mov r4,r0
.next:  ldrb r0,[r4],#1
        cmp r0,#0
        beq .end
        bl putc
        b .next
.end:   pop r4,lr
        mov pc,lr
verdict: cmp r0,#0
        ldi r0,t_good
        ldi r1,t_fault
        movne r0,r1
        b print
hex:    push r4,r5,lr           ; the lowest R1 figures of R0
        mov r4,r0
        mov r5,r1
.next:  sub r5,r5,#1
        mov r2,r5,lsl #2
        mov r0,r4,lsr r2
        and r0,r0,#15
        cmp r0,#10
        addcc r0,r0,#'0'
        addcs r0,r0,#'A'-10
        bl putc
        cmp r5,#0
        bne .next
        pop r4,r5,lr
        mov pc,lr
; the letter R0, where R8 and the variable after the log say: eight rows, in colour 7
putc:   push r4,r5,lr
        strb r0,[r8],#1
        ldi r5,VARS
        ldr r4,[r5,#$60]
        add r1,r4,#4
        str r1,[r5,#$60]
        sub r0,r0,#font_first
        cmp r0,#font_count
        movcs r0,#0
        ldi r1,font
        add r0,r1,r0,lsl #3
        mov r5,#8
.row:   ldrb r1,[r0],#1
        mov r2,#0
        mov r3,#8
.dot:   mov r2,r2,lsl #4
        tst r1,#1
        orrne r2,r2,#7
        mov r1,r1,lsr #1
        subs r3,r3,#1
        bne .dot
        str r2,[r4],#320
        subs r5,r5,#1
        bne .row
        pop r4,r5,lr
        mov pc,lr

; how many times round between two ticks
loops:  ldi r3,VARS+TICKS
        ldr r1,[r3]
.sync:  ldr r2,[r3]
        cmp r2,r1
        beq .sync
        mov r0,#0
.loop:  add r0,r0,#1
        ldr r1,[r3]
        cmp r1,r2
        beq .loop
        mov pc,lr
ticks:  ldi r3,VARS+TICKS       ; waits for R0 of them
        b waits
frames: ldi r3,VARS+FRAMES
waits:  ldr r1,[r3]
        add r1,r1,r0
.wait:  ldr r2,[r3]
        cmp r2,r1
        bne .wait
        mov pc,lr

; what the CMOS memory has at R0: its two wires are bits 0 (data) and 1 of IOC's control
recall: push r4,r5,lr
        mov r4,r0
        bl begin
        mov r0,#$A0
        bl send
        mov r0,r4
        bl send
        bl begin
        mov r0,#$A1
        bl send
        mov r5,#0
        mov r4,#8
.bit:   mov r0,#$FD
        bl wires
        mov r0,#$FF
        bl wires
        ldi r1,IOC
        ldrb r0,[r1]
        and r0,r0,#1
        orr r5,r0,r5,lsl #1
        subs r4,r4,#1
        bne .bit
        mov r0,#1               ; no more, and the end
        bl clocked
        mov r0,#$FC
        bl wires
        mov r0,#$FE
        bl wires
        mov r0,#$FF
        bl wires
        mov r0,r5
        pop r4,r5,lr
        mov pc,lr
begin:  push r4,lr
        mov r0,#$FD
        bl wires
        mov r0,#$FF
        bl wires
        mov r0,#$FE
        bl wires
        mov r0,#$FC
        bl wires
        pop r4,lr
        mov pc,lr
send:   push r4,r5,lr
        mov r4,r0
        mov r5,#8
.bit:   mov r0,r4,lsr #7
        and r0,r0,#1
        bl clocked
        mov r4,r4,lsl #1
        subs r5,r5,#1
        bne .bit
        mov r0,#1               ; its answer
        bl clocked
        pop r4,r5,lr
        mov pc,lr
clocked: push r4,lr
        orr r4,r0,#$FC
        mov r0,r4
        bl wires
        orr r0,r4,#2
        bl wires
        mov r0,r4
        bl wires
        pop r4,lr
        mov pc,lr
wires:  ldi r1,IOC
        strb r0,[r1]
        mov r1,#10
.wait:  subs r1,r1,#1
        bne .wait
        mov pc,lr

; ---- tables ----
; 312 lines of 64 us, of which 256 of 640 dots at 16 MHz show, with a border; sixteen colours and the pointer's three
timing: word $80000000+511*$4000,$84000000+35*$4000,$88000000+107*$4000,$94000000+443*$4000
        word $A0000000+311*$4000,$A4000000+2*$4000,$A8000000+26*$4000,$AC000000+34*$4000
        word $B0000000+290*$4000,$B4000000+298*$4000
        word $98000000+700*$2000,$B8000000+200*$4000,$BC000000+232*$4000
        word $00000000,$0400000F,$080000F0,$0C0000FF,$10000F00,$14000F0F,$18000FF0,$1C000FFF
        word $20000444,$24000448,$28000484,$2C000488,$30000844,$34000848,$38000884,$3C000888
        word $40000400,$440000FF,$48000F0F,$4C000FFF,-1
; where the picture starts, and the control register: the deeper it is the sooner the dots come
depths: word $8C000000+106*$4000,$E0000002
        word $8C000000+110*$4000,$E0000006
        word $8C000000+112*$4000,$E000000A
        word $8C000000+113*$4000,$E000000E
tones:  word $0804,$0401,$0207,-1
t_title: db "VITRINE TESTS THE ACORN ARCHIMEDES",0
t_ram:  db "RAM IN KB ",0
t_good: db " GOOD ",0
t_fault: db " FAULT ",0
t_pages: db " PAGES",0
t_loops: db "LOOPS IN 10 MS ",0
t_arm3: db "  ARM3 ",0
t_cache: db "  WITH ITS CACHE ",0
t_cmos: db "CMOS ",0
t_clock: db "  CLOCK ",0
t_disk: db "DISK CONTROLLER",0
t_super: db " OF A PC ",0
t_hard: db "  HARD DISKS ",0
t_ide:  db "  IDE ",0
t_sound: db "SOUND ",0
t_done: db "DONE",0
t_ready: db "READY",0
t_keys: db "KEYS ",0
t_sticks: db "STICKS ",0
        align 4
        include "../common/font.asm"
