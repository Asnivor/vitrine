; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Olivetti M20: 8K at segment 4. It finds and draws:
;   on the left   the memory map, a line for each segment from 0 to 15: for each of its four blocks of 16K the number of
;                 the last block that is the same memory, by program accesses and by data accesses; -- where nothing is
;   on the right  how much memory there is and whether it is good, traps, arithmetic, loops counted between two ticks of
;                 the timer in ROM and in RAM (the processor's speed and the picture's waits), the ports, the 8086 card
;   below         every code that the keyboard has sent, first its answers to two commands; the buzzer sounds once
;   at the foot   rows of stripes
; The same letters are kept in RAM, at TEXT, where a test can read them.
        cpu z8000

; ---- segment 0: always the motherboard's memory ----
TAGS    equ $0100               ; which block has the same memory as each of the 64, by data accesses; FF none
CODES   equ $0140               ; the same by program accesses
FAULTS  equ $0180
TICKS   equ $0182
TRAPS   equ $0184
CALLED  equ $0186
STOPS   equ $0188
STRAYS  equ $018A
KEYS    equ $018C
CURSOR  equ $018E
BUFFER  equ $0200               ; the keyboard's codes
MOVED   equ $0C00               ; the loop that counts, in RAM
TEXT    equ $1000               ; 32 rows of 64 letters
SHARED  equ $1F00               ; what the 8086 reads and writes
STACK   equ $3FF0
MARK    equ $0010               ; in every block
STUB    equ $0020

COLUMN  equ 34                  ; of the right half
FDC     equ $01
LATCH   equ $21
CRTC    equ $61
PRINT   equ $81
KEYBD   equ $A1
TIMER   equ $121
PIC     equ $140

        org $0000
        dwbe 0, $C000, $8400, start

start:  di vi,nvi
        ldb rl0,#0
        outb LATCH,rl0

; ---- the first block, without a stack: what is wrong is counted in R6 ----
        ldl rr2,#$80000000
        ld r4,#$2000
        clr r6
.fill:  ld r5,r3                ; each word gets its own address, mixed
        exb rl5,rh5
        xor r5,r3
        ld @rr2,r5
        inc r3,#2
        djnz r4,.fill
        ldl rr2,#$80000000
        ld r4,#$2000
.check: ld r5,r3
        exb rl5,rh5
        xor r5,r3
        cp r5,@rr2
        jr z,.good
        inc r6
.good:  com r5                  ; then every bit the other way
        ld @rr2,r5
        cp r5,@rr2
        jr z,.good2
        inc r6
.good2: clr @rr2
        inc r3,#2
        djnz r4,.check
        ldl rr14,#$80000000+STACK
        ld 0:FAULTS,r6

; ---- the picture: 40 characters by 275 lines, of which 32 by 256 show, as the firmware sets it ----
        ldar rr6,crtc_values
        clr r4
.crtc:  outb CRTC,rl4
        ldb rl0,@rr6
        outb CRTC+2,rl0
        inc r7
        inc r4
        cp r4,#16
        jr nz,.crtc

; ---- which blocks are the same memory: each is marked with its number, and the last one stays ----
        ldl rr2,#$80000000+MARK
        clr r4
.mark:  ld @rr2,r4
        calr next_block
        inc r4
        cp r4,#64
        jr nz,.mark
        ldl rr2,#$80000000+MARK
        clr r4
.read:  ld r5,@rr2
        cp r5,#64
        jr ult,.there
        ld r5,#$FF
.there: ldb 0:TAGS(r4),rl5
        ldb 0:CODES(r4),#$FF
        calr next_block
        inc r4
        cp r4,#64
        jr nz,.read

; ---- every other block once: filled, checked, and checked the other way ----
        ldl rr2,#$80004000
        ldk r6,#1               ; the block
        ldk r9,#1               ; how many there are
.block: cpb rl6,0:TAGS(r6)
        jr nz,.skip
        inc r9
        calr test_block
.skip:  calr next_block
        inc r6
        cp r6,#64
        jr nz,.block
        push @rr14,r9

; ---- the same by program accesses: a little routine in each that gives its block's number ----
        ldl rr2,#$80000000+STUB
        clr r6
.stub:  cpb rl6,0:TAGS(r6)
        jr nz,.stubbed
        ld @rr2,#$2105          ; ld r5,#
        ld rr2(#2),r6
        ld r0,#$9E08            ; ret
        ld rr2(#4),r0
.stubbed: calr next_block
        inc r6
        cp r6,#64
        jr nz,.stub
        ldar rr6,always
        clr r1                  ; these need nothing
.call:  ldb rl4,@rr6
        inc r7
        clrb rh4
        cpb rl4,#$FF
        jr z,.called
        testb rl1
        jr z,.go
        cpb 0:TAGS(r4),#$FF     ; the cards' have to be there
        jr z,.call
        cpb rl4,#$30            ; a block that the third 32K card has as data only
        jr nz,.go
        cpb 0:TAGS+$2F,#$FF
        jr z,.call
.go:    ld r2,r4
        srl r2,#2
        exb rl2,rh2
        ld r3,r4
        and r3,#3
        rrc r3                  ; to the top two bits
        rrc r3
        rrc r3
        and r3,#$C000
        add r3,#STUB
        ld r5,#$FF
        call @rr2
        ldb 0:CODES(r4),rl5
        jr .call
.called: testb rl1
        jr nz,.mapped
        ldb rl1,#1
        jr .call                ; the second list follows the first
.mapped:

; ---- an empty screen, the program status area, the interrupts ----
        ldl rr2,#$83000000
        ld r4,#$2000
.blank: clr @rr2
        inc r3,#2
        djnz r4,.blank
        ldl rr2,#$80000000+TEXT
        ld r4,#64*32/2
.space: ld @rr2,#$2020
        inc r3,#2
        djnz r4,.space
        ldl rr2,#$80000000
        ldar rr6,status_area
        ld r4,#(status_end-status_area)/2
        ldir @rr2,@rr6,r4
        ld r0,#$8000
        ldctl psapseg,r0
        clr r0
        ldctl psapoff,r0
        ldl rr2,#$80000000+FAULTS+2 ; and no counts yet
        ldk r4,#7
.zero:  clr @rr2
        inc r3,#2
        djnz r4,.zero

        ldb rl0,#$B4            ; channel 2: a tick 50 times a second
        outb TIMER+6,rl0
        ld r0,#24615
        outb TIMER+4,rl0
        outb TIMER+4,rh0
        ldb rl0,#$76            ; channel 1: the keyboard's 1200 baud, 16 times
        outb TIMER+6,rl0
        ldb rl0,#64
        outb TIMER+2,rl0
        clrb rl0
        outb TIMER+2,rl0
        ldb rl0,#$CE            ; eight bits, two stop bits
        outb KEYBD+2,rl0
        ldb rl0,#$15            ; on
        outb KEYBD+2,rl0
        ld r0,#$13*2            ; the 8259 is on lines 1 to 8 of the bus
        out PIC,r0
        clr r0
        out PIC+2,r0
        ld r0,#1*2
        out PIC+2,r0
        ld r0,#$EF*2            ; the keyboard's request alone
        out PIC+2,r0

; ---- what was found ----
        ld r1,#0*64+0
        ldar rr6,t_title
        calr print
        ld r1,#2*64+3
        ldar rr6,t_map
        calr print
        clr r8                  ; the segment
.row:   ld r1,r8
        add r1,#3
        sll r1,#6
        ld r0,r8
        calr hex
        inc r1
        ld r5,r8
        sll r5,#2
        ld r9,#CODES
        calr four
        inc r1,#2
        ld r9,#TAGS
        calr four
        inc r8
        cp r8,#16
        jr nz,.row

        ld r1,#3*64+COLUMN
        ldar rr6,t_memory
        calr print
        pop r0,@rr14
        sll r0,#4
        calr decimal
        ldar rr6,t_k
        calr print
        ld r0,0:FAULTS
        calr verdict

; ---- traps: a segment that isn't there, and a system call ----
        ld r1,#4*64+COLUMN
        ldar rr6,t_trap
        calr print
        ld r0,$7F:0
        nop
        ld r0,0:TRAPS
        dec r0
        calr verdict
        ld r1,#5*64+COLUMN
        ldar rr6,t_call
        calr print
        sc #$5A
        ld r0,0:CALLED
        sub r0,#$7F5A
        calr verdict

; ---- arithmetic: a product divided again, words and long words ----
        ld r1,#6*64+COLUMN
        ldar rr6,t_sums
        calr print
        clr r10
        ld r3,#-12345
        mult rr2,#321
        cpl rr2,#-3962745
        jr z,.mult
        inc r10
.mult:  add r3,#7               ; no carry, for the low word is $8887
        subl rr2,#14            ; towards zero: the remainder is negative
        div rr2,#321
        cp r3,#-12345
        jr z,.div
        inc r10
.div:   cp r2,#-7
        jr z,.rest
        inc r10
.rest:  ldl rr6,#$12345678
        multl rq4,#$01000193
        addl rr6,#5
        divl rq4,#$01000193
        cpl rr6,#$12345678
        jr z,.divl
        inc r10
.divl:  cpl rr4,#5
        jr z,.long
        inc r10
.long:  ld r0,r10
        calr verdict

; ---- the timer's interrupt, and the processor's speed ----
        ei nvi
        ld r1,#7*64+COLUMN
        ldar rr6,t_rom
        calr print
        calr count_loops
        ld r0,r5
        calr decimal
        ldar rr6,count_loops    ; and once more from RAM
        ldl rr2,#$80000000+MOVED
        ld r4,#(count_end-count_loops)/2
        ldir @rr2,@rr6,r4
        ld r1,#8*64+COLUMN
        ldar rr6,t_ram
        calr print
        call 0:MOVED
        ld r0,r5
        calr decimal

; ---- ports ----
        ld r1,#9*64+COLUMN
        ldar rr6,t_latch
        calr print
        inb rl0,LATCH
        calr hex
        ld r1,#10*64+COLUMN
        ldar rr6,t_printer
        calr print
        ldb rl0,#$A2            ; port A with its strobe, port B in
        outb PRINT+6,rl0
        inb rl0,PRINT+2
        calr hex
        inc r1
        ldb rl0,#'M'
        outb PRINT,rl0
        inb rl0,PRINT+4         ; full
        calr hex
        inc r1
        ldb rl0,#$0B            ; the strobe
        outb PRINT+6,rl0
        ldb rl0,#$0A
        outb PRINT+6,rl0
        inb rl0,PRINT+4         ; and empty, if there is a printer
        calr hex
        ld r1,#11*64+COLUMN
        ldar rr6,t_disk
        calr print
        ldb rl0,#1              ; drive 0
        outb LATCH,rl0
        clrb rl0                ; to track 0
        outb FDC,rl0
        clr r4
.seek:  inb rl0,FDC
        bitb rl0,#0
        jr z,.sought
        djnz r4,.seek
.sought: calr hex
        inc r1
        ldb rl0,#$88            ; a sector, from a drive that isn't ready
        outb FDC,rl0
        clr r4
.sector: inb rl0,FDC
        bitb rl0,#0
        jr z,.ended
        djnz r4,.sector
.ended: calr hex
        clrb rl0
        outb LATCH,rl0

; ---- the 8086 card ----
        ld r1,#12*64+COLUMN
        ldar rr6,t_card
        calr print
        out $3FFA,r0            ; it answers with an NMI, by which the firmware finds it
        nop
        nop
        test 0:STOPS
        jr z,.none
        clr 0:STOPS
        ld 0:SHARED,#$1234
        out $3FFC,r0            ; the Z8001 stops here, until the card writes to its own port
        nop
        nop
        test 0:STOPS
        jr nz,.card
.none:  ldar rr6,t_none
        calr print
        jr .no_card
.card:  clr r10
        cp 0:SHARED+2,#$2345
        jr z,.word
        inc r10
.word:  cpb 0:SHARED+5,#$5A
        jr z,.byte
        inc r10
.byte:  inb rl0,LATCH
        cpb rl0,0:SHARED+7
        jr z,.port
        inc r10
.port:  ld r0,r10
        calr verdict
.no_card:

; ---- every letter, and stripes ----
        ld r1,#14*64+COLUMN
        ld r9,#32
.letters: ld r0,r9
        calr putc
        ld r0,r1
        and r0,#63
        cp r0,#63
        jr nz,.on
        add r1,#COLUMN+1
.on:    inc r9
        cp r9,#96
        jr nz,.letters
        ldl rr2,#$83003C00      ; lines 240 to 255
        ld r4,#16*32
        ld r5,#$8001
.stripes: ld r0,r3
        and r0,#$3F
        jr nz,.same
        rl r5
.same:  ld @rr2,r5
        inc r3,#2
        djnz r4,.stripes

        ld r1,#18*64+COLUMN
        ldar rr6,t_strays
        calr print
        ld r0,0:STRAYS
        calr decimal
        ld r1,#20*64
        ldar rr6,t_keys
        calr print
        ld r1,#29*64
        ldar rr6,t_done
        calr print

; ---- the keyboard, for ever ----
        ei vi
        ldb rl0,#$03            ; which keyboard are you?
        calr command
        ldb rl0,#$80            ; test yourself
        calr command
        ldb rl0,#$0A            ; sound
        calr command
        clr r8                  ; how many codes have been shown
keys:   cp r8,0:KEYS
        jr z,keys
        cp r8,#7*32             ; seven rows are enough
        jr uge,keys
        ld r1,r8
        add r1,r1
        add r1,#21*64
        ldb rl0,0:BUFFER(r8)
        inc r8
        calr hex
        jr keys

; ---- the parts used above ----
; RR2 to the next block of 16K
next_block:
        add r3,#$4000
        ret nc
        add r2,#$0100
        ret

; tests the block at RR2 and leaves it empty but for its number; R0, R4 and R5 are lost
test_block:
        pushl @rr14,rr2
        ld r4,#$2000
.fill:  ld r5,r3
        exb rl5,rh5
        xor r5,r3
        xorb rl5,rl6            ; each block's own
        ld @rr2,r5
        inc r3,#2
        djnz r4,.fill
        popl rr2,@rr14
        pushl @rr14,rr2
        ld r4,#$2000
.check: ld r5,r3
        exb rl5,rh5
        xor r5,r3
        xorb rl5,rl6
        cp r5,@rr2
        jr z,.good
        inc 0:FAULTS
.good:  com r5
        ld @rr2,r5
        cp r5,@rr2
        jr z,.good2
        inc 0:FAULTS
.good2: clr @rr2
        inc r3,#2
        djnz r4,.check
        popl rr2,@rr14
        ret

; how often this goes round between two ticks, in R5
count_loops:
        ld r4,0:TICKS
.start: cp r4,0:TICKS
        jr z,.start
        ld r4,0:TICKS
        clr r5
.loop:  inc r5
        cp r4,0:TICKS
        jr z,.loop
        ret
count_end:

; sends RL0 to the keyboard
command:
        inb rh0,KEYBD+2
        bitb rh0,#0
        jr z,command
        outb KEYBD,rl0
        ret

; four of a map's numbers, from the one at R9 + R5
four:   ldk r4,#4
.next:  ld r10,r9
        add r10,r5
        ldb rl0,0:0(r10)
        cpb rl0,#$FF
        jr z,.none
        calr hex
        jr .on
.none:  ldb rl0,#'-'
        calr putc
        ldb rl0,#'-'
        calr putc
.on:    inc r1
        inc r5
        djnz r4,.next
        sub r5,#4
        ret

; GOOD if R0 is 0, or else FAULT
verdict:
        ldar rr6,t_good
        test r0
        jr z,print
        ldar rr6,t_fault

; the letters at RR6, up to a 0; R1 is the place, a row of 64 after another
print:  ldb rl0,@rr6
        inc r7
        testb rl0
        ret z
        calr putc
        jr print

; RL0 in hexadecimal
hex:    push @rr14,r0
        srlb rl0,#4
        calr .digit
        pop r0,@rr14
.digit: andb rl0,#15
        addb rl0,#'0'
        cpb rl0,#'9'
        jr ule,putc
        addb rl0,#'A'-'9'-1

; the letter RL0 at R1, which goes on by one
putc:   pushl @rr14,rr2
        pushl @rr14,rr4
        ldb 0:TEXT(r1),rl0
        clrb rh0
        sub r0,#font_first
        sll r0,#3
        ld r5,r0                ; where its drawing is
        ld r3,r1
        and r3,#$FFC0
        sll r3,#3
        ld r4,r1
        and r4,#63
        add r3,r4
        ld r2,#$8300
        ldk r4,#8
.line:  ldb rl0,4:font(r5)
        ldb @rr2,rl0
        inc r5
        add r3,#64
        djnz r4,.line
        popl rr4,@rr14
        popl rr2,@rr14
        inc r1
        ret

; R0 in five digits; R2 to R4 are lost
decimal:
        ld r3,r0
        ldk r4,#5
.divide: clr r2
        div rr2,#10
        push @rr14,r2
        djnz r4,.divide
        ldk r4,#5
.digit: pop r0,@rr14
        add r0,#'0'
        calr putc
        djnz r4,.digit
        ret

; ---- interrupts and traps ----
on_stray: inc 0:STRAYS
        iret
on_call: push @rr14,r0
        ld r0,rr14(#2)          ; the instruction itself
        ld 0:CALLED,r0
        pop r0,@rr14
        iret
on_segment: inc 0:TRAPS
        iret
on_stop: inc 0:STOPS
        iret
on_tick: inc 0:TICKS
        iret
on_key: pushl @rr14,rr0
        inb rl0,KEYBD
        ld r1,0:KEYS
        cp r1,#$0800
        jr uge,.full
        ldb 0:BUFFER(r1),rl0
        inc 0:KEYS
.full:  ld r0,#$20*2            ; the interrupt is over
        out PIC,r0
        popl rr0,@rr14
        iret

        align 2
status_area:                    ; a new FCW and address for each
        dwbe 0,0,0,0
        dwbe 0,$C000,$8400,on_stray ; an instruction for a coprocessor
        dwbe 0,$C000,$8400,on_stray ; a privileged one
        dwbe 0,$C000,$8400,on_call
        dwbe 0,$C000,$8400,on_segment
        dwbe 0,$C000,$8400,on_stop  ; NMI: the 8086 card
        dwbe 0,$C000,$8400,on_tick  ; NVI
        dwbe 0,$C000                ; VI, and an address for each request of the 8259
        dwbe $8400,on_stray,$8400,on_stray,$8400,on_stray,$8400,on_stray
        dwbe $8400,on_key,$8400,on_stray,$8400,on_stray,$8400,on_stray
status_end:

crtc_values: db 39,32,34,5,16,3,16,16,0,15,$20,0,0,0,0,0
; the motherboard's blocks that a program can run in, then the cards'
always: db $00,$01,$02,$03,$04,$05,$06,$08,$09,$0A,$0C,$18,$19,$1A,$20,$21,$24,$25,$28,$29,$FF
        db $0B,$22,$23,$26,$27,$2A,$2B,$2C,$2D,$2E,$2F,$30,$31,$32,$33,$34,$35,$36
        db $37,$38,$39,$3A,$3B,$3C,$3D,$3E,$3F,$FF

t_title: db "VITRINE TEST ROM - OLIVETTI M20",0
t_map:  db "PROGRAM      DATA",0
t_memory: db "MEMORY ",0
t_k:    db "K ",0
t_trap: db "SEGMENT TRAP ",0
t_call: db "SYSTEM CALL ",0
t_sums: db "ARITHMETIC ",0
t_rom:  db "LOOPS A TICK, ROM ",0
t_ram:  db "LOOPS A TICK, RAM ",0
t_latch: db "SYSTEM LATCH ",0
t_printer: db "PRINTER ",0
t_disk: db "DRIVE 0, EMPTY ",0
t_card: db "8086 CARD ",0
t_none: db "NONE",0
t_strays: db "STRAY INTERRUPTS ",0
t_keys: db "KEYBOARD CODES:",0
t_good: db "GOOD",0
t_fault: db "FAULT",0
t_done: db "DONE",0

        include "../common/font.asm"
