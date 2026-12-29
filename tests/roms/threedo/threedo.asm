; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the 3DO: 8K, which show again and again in the 1M of the system ROM. It copies itself into
; the memory, draws nine cels of different kinds below its text, plays a tone on each side, and writes what it found, of
; which TEXT in the DRAM has the letters:
;   MEMORY    how many MB hold their own number
;   TRAPS     a software interrupt, an undefined instruction, and a unit on the expansion bus that isn't there
;   MATRIX    a vector doubled by the matrix unit
;   KEPT      a byte written to the memory that a battery keeps, and read again
;   LOOPS     counted between two interrupts of a timer, 10 ms apart
;   DISC      the text in the disc's sector 16, read by DMA
;   PADS      the words from the control pads, as they are held
        cpu armbe
MADAM   equ $03300000
CLIO    equ $03400000
ROM     equ $03000000
KEPT    equ $03140000
SCREEN  equ $00200000           ; 320 by 240, two rows in a word
LIST    equ $002F0000

VARS    equ $7000
TICKS   equ VARS+0
FRAMES  equ VARS+4
PLAYED  equ VARS+8              ; answers of the pads
ABORTED equ VARS+12
PADSOUT equ VARS+$20
PADSIN  equ VARS+$40
STACK   equ $7800
TEXT    equ $8000               ; 17 rows of 40
SHADES  equ $9000               ; a picture of 32 by 32
SOUND   equ $A000
SECTOR  equ $C000

        org 0
        b start
        b undefined
        b software
        b stuck
        b abort
        b stuck
        b stuck
; ---- the fast interrupt, the only one: R8 to R12 are its own ----
fiq:    ldi r8,CLIO
        ldr r9,[r8,#$40]
        mov r10,#VARS
        tst r9,#$400            ; timer 1
        beq .line
        mov r11,#$400
        str r11,[r8,#$44]
        ldr r11,[r10,#0]
        add r11,r11,#1
        str r11,[r10,#0]
.line:  tst r9,#2
        beq .pads
        mov r11,#2
        str r11,[r8,#$44]
        ldr r11,[r10,#4]
        add r11,r11,#1
        str r11,[r10,#4]
.pads:  tst r9,#$80000000       ; in the second word
        beq .done
        mov r11,#1
        str r11,[r8,#$64]
        ldr r11,[r10,#8]
        add r11,r11,#1
        str r11,[r10,#8]
.done:  subs pc,lr,#4

undefined:
        mov r12,#$A5
        movs pc,lr
software:
        mov r11,#$5A
        movs pc,lr
stuck:  b stuck
abort:  str lr,[sp]             ; this mode's R13 is ABORTED
        subs pc,lr,#4

start:  ldi r0,ROM+high
        mov pc,r0
high:   ldi r1,MADAM
        mov r0,#$29             ; two sets of 1M, and 1M of video RAM
        str r0,[r1,#4]
        mov r0,#0
        str r0,[r0]             ; and the ROM is gone from 0

; ---- memory: from the top down each MB gets its number ----
        ldi r0,$FFFF0
        mov r1,#15
.mark:  add r2,r0,r1,lsl #20
        str r1,[r2]
        subs r1,r1,#1
        bpl .mark
        mov r9,#0
        mov r1,#0
.count: add r2,r0,r1,lsl #20
        mvn r3,r1
        ldr r4,[r2]
        cmp r4,r1
        bne .next
        str r3,[r2]
        ldr r4,[r2]
        cmp r4,r3
        addeq r9,r9,#1
.next:  add r1,r1,#1
        cmp r1,#16
        bne .count

; ---- on in the memory ----
        ldi r0,ROM
        mov r1,#0
.copy:  ldr r2,[r0,r1]
        str r2,[r1]
        add r1,r1,#4
        cmp r1,#$2000
        bne .copy
        mov r2,#0
.clear: str r2,[r1]
        add r1,r1,#4
        cmp r1,#$10000
        bne .clear
        ldi r0,low
        mov pc,r0
low:    mov r0,#$D7             ; the abort mode's stack pointer
        msr cpsr,r0
        ldi sp,ABORTED
        mov r0,#$D3
        msr cpsr,r0
        ldi sp,STACK

        ldi r0,TEXT             ; blanks
        ldi r1,$20202020
        mov r2,#170
.blank: str r1,[r0],#4
        subs r2,r2,#1
        bne .blank

; ---- the screen ----
        ldi r0,SCREEN
        mov r1,#0
        mov r2,#$9600
.wipe:  str r1,[r0],#4
        subs r2,r2,#1
        bne .wipe
        ldi r0,LIST
        ldi r1,list
        mov r2,#4
.entry: ldr r3,[r1],#4
        str r3,[r0],#4
        subs r2,r2,#1
        bne .entry
        mov r2,#0               ; 32 grey steps for the palette
.grey:  mov r3,r2,lsl #3
        orr r3,r3,r2,lsr #2
        orr r3,r3,r3,lsl #8
        orr r3,r3,r3,lsl #8
        bic r3,r3,#$FF000000
        orr r3,r3,r2,lsl #24
        str r3,[r0],#4
        add r2,r2,#1
        cmp r2,#32
        bne .grey
        ldi r3,$E0000060        ; the background: a dark blue
        str r3,[r0]
        ldi r0,LIST+$100
        mov r2,#13              ; both lists that follow
.lists: ldr r3,[r1],#4
        str r3,[r0],#4
        subs r2,r2,#1
        bne .lists
        ldi r12,MADAM
        ldi r11,CLIO
        ldi r0,LIST
        str r0,[r12,#$580]
        mov r0,#$6000
        str r0,[r12,#8]

; ---- interrupts: line 5, timer 1 each 10 ms, the pads ----
        mov r0,#5
        str r0,[r11,#$0C]
        mvn r0,#0
        str r0,[r11,#$44]
        str r0,[r11,#$64]
        mov r0,#624
        str r0,[r11,#$108]
        str r0,[r11,#$10C]
        mov r0,#336
        str r0,[r11,#$220]
        mov r0,#$30
        str r0,[r11,#$200]
        ldi r0,$402
        str r0,[r11,#$48]
        mov r0,#1
        str r0,[r11,#$68]
        mov r0,#$93             ; the fast interrupt may come
        msr cpsr,r0

; ---- what it finds ----
        ldi r8,TEXT
        ldi r0,t_title
        bl print
        ldi r8,TEXT+80
        ldi r0,t_memory
        bl print
        mov r0,r9
        mov r1,#1
        bl hex
        ldi r0,t_mb
        bl print

        ldi r8,TEXT+120
        ldi r0,t_traps
        bl print
        mov r9,#0
        mov r12,#0
        push r11
        mov r11,#0
        swi 0
        cmp r11,#$5A
        addeq r9,r9,#1
        pop r11
        word $E7F000F0          ; nothing that an ARM60 knows
        cmp r12,#$A5
        addeq r9,r9,#1
        ldi r12,MADAM
        mov r0,#5               ; a unit that isn't there
        str r0,[r11,#$500]
        ldr r0,[r11,#$540]
        mov r0,#0
        str r0,[r11,#$500]
        ldi r1,ABORTED
        ldr r0,[r1]
        cmp r0,#0
        ldr r0,[r12,#$20]
        addne r9,r9,r0,lsr #2
        cmp r9,#3
        bl verdict

        ldi r8,TEXT+160
        ldi r0,t_matrix
        bl print
        mov r0,#$600
        add r0,r12,r0
        mov r1,#0
        mov r3,#$20000          ; two
        mov r4,#0
.matrix: and r2,r1,#3
        cmp r2,r1,lsr #2
        streq r3,[r0,r1,lsl #2]
        strne r4,[r0,r1,lsl #2]
        add r1,r1,#1
        cmp r1,#16
        bne .matrix
        mov r2,#$10000          ; one to four
.vector: str r2,[r0,r1,lsl #2]
        add r2,r2,#$10000
        add r1,r1,#1
        cmp r1,#20
        bne .vector
        mov r1,#1
        str r1,[r0,#$1FC]
        ldr r1,[r0,#$70]
        ldr r2,[r0,#$74]
        ldr r3,[r0,#$78]
        ldr r4,[r0,#$7C]
        add r1,r1,r2,lsl #4
        add r1,r1,r3,lsl #8
        add r1,r1,r4,lsl #12
        ldi r2,$86420000
        cmp r1,r2
        bl verdict

        ldi r8,TEXT+200
        ldi r0,t_kept
        bl print
        ldi r1,KEPT+$400
        ldrb r2,[r1,#3]
        mov r0,#$A5
        strb r0,[r1,#3]
        ldr r3,[r1]
        strb r2,[r1,#3]
        cmp r3,#$A5
        bl verdict

        ldi r8,TEXT+240
        ldi r0,t_loops
        bl print
        ldi r3,TICKS
        ldr r1,[r3]
.sync:  ldr r2,[r3]
        cmp r2,r1
        beq .sync
        mov r0,#0
.loop:  add r0,r0,#1
        ldr r1,[r3]
        cmp r1,r2
        beq .loop
        mov r1,#4
        bl hex

        bl sound
        ldi r8,TEXT+280
        ldi r0,t_sound
        bl print
        bl show
        bl cels
        bl disc
        bl show

; ---- the pads, for ever ----
again:  ldi r1,FRAMES
        ldr r2,[r1]
.wait:  ldr r3,[r1]
        cmp r3,r2
        beq .wait
        ldi r0,PADSIN
        str r0,[r12,#$570]
        mov r0,#8               ; three words
        str r0,[r12,#$574]
        ldi r0,PADSOUT
        str r0,[r12,#$578]
        ldr r4,[r1,#4]
        ldr r0,[r12,#8]
        orr r0,r0,#$8000
        str r0,[r12,#8]
.answer: ldr r0,[r1,#4]
        cmp r0,r4
        beq .answer
        ldi r8,TEXT+400
        ldi r0,t_pads
        bl print
        ldi r1,PADSIN
        ldr r0,[r1,#4]
        mov r1,#8
        bl hex
        add r8,r8,#1
        ldi r1,PADSIN
        ldr r0,[r1,#8]
        mov r1,#8
        bl hex
        mov r0,#10
        bl drawrow
        b again

; ---- sound: a program that hands two queues on to the converter ----
sound:  mov r0,#4
        ldi r1,CLIO+$17FC
        str r0,[r1]             ; reset
        mov r0,#0
        str r0,[r1]
        ldi r1,CLIO+$1800
        ldi r2,program
        mov r3,#4
.words: ldr r0,[r2],#4
        str r0,[r1],#4
        subs r3,r3,#1
        bne .words
        ldi r1,SOUND            ; 100 samples of a square wave for the left, half as long for the right
        mov r2,#0
        ldi r4,$20002000
        ldi r5,$E000E000
.wave:  cmp r2,#25
        strcc r4,[r1]
        strcs r5,[r1]
        and r3,r2,#31
        cmp r3,#16
        strcc r4,[r1,#256]
        strcs r5,[r1,#256]
        add r1,r1,#4
        add r2,r2,#1
        cmp r2,#64
        bne .wave
        ldi r1,SOUND
        str r1,[r12,#$400]
        str r1,[r12,#$408]
        mov r2,#196
        str r2,[r12,#$404]
        str r2,[r12,#$40C]
        add r1,r1,#256
        str r1,[r12,#$410]
        str r1,[r12,#$418]
        mov r2,#252
        str r2,[r12,#$414]
        str r2,[r12,#$41C]
        ldi r1,CLIO+$300
        mov r0,#3
        str r0,[r1]
        str r0,[r1,#4]
        mov r0,#1
        ldi r1,CLIO+$17FC
        str r0,[r1]
        mov pc,lr

; ---- cels ----
cels:   ldi r0,SHADES           ; red to the right, green down, blue against both
        mov r1,#0
.row:   mov r2,#0
.dot:   mov r3,r2,lsl #10
        orr r3,r3,r1,lsl #5
        rsb r4,r2,#31
        orr r3,r3,r4
        mov r3,r3,lsl #16
        add r2,r2,#1
        orr r3,r3,r2,lsl #10
        orr r3,r3,r1,lsl #5
        rsb r4,r2,#31
        orr r3,r3,r4
        str r3,[r0],#4
        add r2,r2,#1
        cmp r2,#32
        bne .dot
        add r1,r1,#1
        cmp r1,#32
        bne .row
        ldi r0,$E1500000
        str r0,[r12,#$110]
        ldi r0,$1414
        str r0,[r12,#$130]
        ldi r0,$00EF013F
        str r0,[r12,#$134]
        ldi r0,SCREEN
        str r0,[r12,#$138]
        str r0,[r12,#$13C]
        ldi r0,c_plain
        str r0,[r12,#$5A4]
        str r0,[r12,#$100]
.draws: str r0,[r12,#$108]      ; an interrupt lets the processor in, and this the engine again
        ldr r0,[r12,#$28]
        tst r0,#$10
        bne .draws
        mov pc,lr

; ---- the disc ----
disc:   push lr
        ldi r8,TEXT+320
        ldi r0,t_disc
        bl print
        ldi r1,CLIO+$500
        mov r0,#0
        str r0,[r1]
        ldi r2,c_status
        bl command
        bl answer               ; the command's own byte, and the status
        bl answer
        tst r0,#$40
        ldi r0,t_none
        beq .say
        ldi r0,SECTOR
        str r0,[r12,#$540]
        ldi r0,2044
        str r0,[r12,#$544]
        ldi r2,c_read
        bl command
        ldi r3,CLIO+$300
        mov r0,#$100000
        str r0,[r3,#4]
        mov r0,#$800
        str r0,[r3,#$100]
.wait:  ldr r0,[r11,#$40]
        tst r0,#$20000000
        beq .wait
        bl answer
        bl answer
        ldi r0,SECTOR+8
.say:   bl print
        pop lr
        mov pc,lr

command: mov r3,#7              ; at R2, to CLIO+$500 in R1
.byte:  ldrb r0,[r2],#1
        str r0,[r1,#$80]
        subs r3,r3,#1
        bne .byte
        mov pc,lr
answer: ldr r0,[r1,#$40]
        tst r0,#$10
        beq answer
        ldr r0,[r1,#$80]
        mov pc,lr

; ---- text: R8 is where it goes ----
verdict: ldi r0,t_good
        beq print
        ldi r0,t_fault
print:  ldrb r1,[r0],#1
        cmp r1,#0
        moveq pc,lr
        strb r1,[r8],#1
        b print

hex:    sub r1,r1,#1            ; R1 digits of R0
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

show:   push r4,lr
        mov r4,#0
.row:   mov r0,r4
        bl drawrow
        add r4,r4,#1
        cmp r4,#17
        bne .row
        pop r4,lr
        mov pc,lr

; the row R0 of TEXT: letters of 8 by 8
drawrow: push r4,r5,r6,r7,r9,r10,r11,lr
        add r0,r0,r0,lsl #2
        ldi r4,TEXT
        add r4,r4,r0,lsl #3     ; 40 letters
        ldi r5,SCREEN
        add r5,r5,r0,lsl #10    ; 5120 bytes
        ldi r9,font
        mov r6,#40
.letter: ldrb r7,[r4],#1
        sub r7,r7,#font_first
        cmp r7,#font_count
        movcs r7,#0
        add r7,r9,r7,lsl #3
        mov r10,r5
        mov r11,#4
.pair:  ldrb r0,[r7],#1         ; two rows go into one of words
        ldrb r1,[r7],#1
        mov r3,#8
.dot:   mov r2,#0
        tst r0,#$80
        orrne r2,r2,#$7F000000  ; white
        orrne r2,r2,#$00FF0000
        tst r1,#$80
        orrne r2,r2,#$7F00
        orrne r2,r2,#$00FF
        str r2,[r10],#4
        mov r0,r0,lsl #1
        mov r1,r1,lsl #1
        subs r3,r3,#1
        bne .dot
        add r10,r10,#1248
        subs r11,r11,#1
        bne .pair
        add r5,r5,#32
        subs r6,r6,#1
        bne .letter
        pop r4,r5,r6,r7,r9,r10,r11,lr
        mov pc,lr

; ---- the display's list: 16 lines out of sight with the palette, 136 as they are, 104 smoothed ----
list:   word $00004210,0,0,LIST+$100
        word $00238288,SCREEN,SCREEN,LIST+$120
        word $C0400010,0,0,0
        word $00220268,0,0,LIST
        word $C040029C

; ---- the sound processor's program ----
program: word $9BEBF000         ; a frame for each sample of the converter
        word $9BFE80F0          ; left: queue 0
        word $9BFF80F1          ; right: queue 1
        word $83808380          ; sleep

; ---- control blocks: flags, next, picture, palette, X, Y, DX, DY, the same down, their changes, the pixel processor,
; and the picture's two words ----
c_plain:                        ; as it is
        word $3F660030,c_large,SHADES,0,8*65536,144*65536
        word $00100000,0,0,$00010000,0,0,$1F001F00,$000007D6,$000E101F
c_large:                        ; twice as large
        word $3F660030,c_turned,SHADES,0,48*65536,144*65536
        word $00200000,0,0,$00020000,0,0,$1F001F00,$000007D6,$000E101F
c_turned:                       ; turned, by 1.5
        word $3F660030,c_mixed,SHADES,0,170*65536,144*65536
        word $00133333,$000E6666,$FFFF199A,$00013333,0,0,$1F001F00,$000007D6,$000E101F
c_mixed:                        ; half of it, half of what is there
        word $3F660030,c_odd,SHADES,0,64*65536,170*65536
        word $00100000,0,0,$00010000,0,0,$1F811F81,$000007D6,$000E101F
c_odd:                          ; exclusive or
        word $3F660830,c_maria,SHADES,0,100*65536,190*65536
        word $00100000,0,0,$00010000,0,0,$1F801F80,$000007D6,$000E101F
c_maria:                        ; half as large, a pixel for each or none
        word $3F661030,c_bent,SHADES,0,8*65536,184*65536
        word $00080000,0,0,$00008000,0,0,$1F001F00,$000007D6,$000E101F
c_bent:                         ; wider with every row
        word $3F660030,c_palette,SHADES,0,8*65536,204*65536
        word $00080000,0,0,$00010000,$00008000,0,$1F001F00,$000007D6,$000E101F
c_palette:                      ; sixteen colours, by three
        word $3FE60010,c_packed,sixteen,colours,240*65536,144*65536
        word $00300000,0,0,$00030000,0,0,$1F001F00,$000003C3,$0000000F
c_packed:                       ; the same colours in runs, over the edge
        word $7F660210,0,packed,colours,280*65536,204*65536
        word $00200000,0,0,$00030000,0,0,$1F001F00,$000001C3

colours: word $00007FFF,$7C0003E0,$001F7FE0,$7C1F03FF,$3DEF4000,$02000010,$42004010,$02105294
sixteen: word $01234567,$89ABCDEF,$12345678,$9ABCDEF0,$23456789,$ABCDEF01,$3456789A,$BCDEF012
        word $456789AB,$CDEF0123,$56789ABC,$DEF01234,$6789ABCD,$EF012345,$789ABCDE,$F0123456
        word $89ABCDEF,$01234567,$9ABCDEF0,$12345678,$ABCDEF01,$23456789,$BCDEF012,$3456789A
        word $CDEF0123,$456789AB,$DEF01234,$56789ABC,$EF012345,$6789ABCD,$F0123456,$789ABCDE
; a row: how many words follow the second, eight pixels, eight clear ones, eight of one colour, the end
packed: word $01471234,$567887C7,$90000000,$01472345,$678987C7,$A0000000
        word $01473456,$789A87C7,$B0000000,$01474567,$89AB87C7,$C0000000
        word $01475678,$9ABC87C7,$D0000000,$01476789,$ABCD87C7,$E0000000
        word $0147789A,$BCDE87C7,$10000000,$014789AB,$CDEF87C7,$20000000

c_status: db $05,0,0,0,0,0,0
c_read: db $10,0,0,16,1,0,1     ; sector 16 by its number, one

t_title: db "VITRINE TEST ROM - 3DO",0
t_memory: db "MEMORY ",0
t_mb:   db " MB",0
t_traps: db "TRAPS ",0
t_matrix: db "MATRIX ",0
t_kept: db "KEPT ",0
t_loops: db "LOOPS IN 10 MS ",0
t_sound: db "SOUND: 441 HZ LEFT, 689 RIGHT",0
t_disc: db "DISC ",0
t_none: db "NONE",0
t_pads: db "PADS ",0
t_good: db "GOOD",0
t_fault: db "FAULT",0

        include "../common/font.asm"
