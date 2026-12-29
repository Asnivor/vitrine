; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test cartridge for the Game Boy Advance, with 32K of battery RAM. The console starts it without its
; logo: Nintendo's isn't in it. What it says is on the panel and, for the test, from the start of the fast RAM on.
; The rows:
;   0  the title
;   1  both RAMs
;   2  the picture's RAM, by halfwords, and by bytes, which fill both halves
;   3  the processor: long products, a shift by a register, and a routine in Thumb code
;   4  the BIOS: a quotient, a root, a copy
;   5  a transfer of 256 words from the cartridge to the slow RAM, and how many cycles it took
;   6  the timer's interrupts in sixteen pictures, and the lines': all of them, and line 100
;   7  the cartridge's RAM
;   8  the voices: the four old ones, then the samples
;   9  the buttons that have been held since the start
; Below, the BIOS turns a wheel of sixteen colours and the letters of our name, which are half transparent, and a
; transfer for each line shades the ground.
        cpu arm7tdmi
WORK    equ $02000000           ; the slow RAM: a copy of 1K, then the samples
SAMPLES equ $02001000
SHADES  equ $02002000
LOG     equ $03000000
VARS    equ $03000400
FIRST   equ $03000800           ; of the fast RAM that is tested
IO      equ $04000000
PALETTE equ $05000000
TILES   equ $06000000
WHEEL   equ $06008000
WHEELS  equ $0600F000           ; the wheel's map
MAP     equ $0600F800
LETTERS equ $06010000
OAM     equ $07000000
SAVED   equ $0E000000

TIMES   equ 0                   ; the variables, from VARS on
LINES   equ 4
MATCHES equ 8
SEEN    equ 12
FRAMES  equ 16
TURN    equ 20                  ; what the BIOS is asked for the letters and for the wheel
ROUND   equ 32

        org $08000000
        b start
        ds $080000A0-$
        db "VITRINETEST",0
        db "ATSEVT",$96,0,0
        ds 7
        db 0,$19,0,0            ; the version, then the sum of the header

start:  ldi r12,IO
        mov r0,#0
        str r0,[r12,#$208]      ; no interrupts yet
        mov r1,#$80             ; a dark panel meanwhile
        str r1,[r12]
        ldi r1,LOG
        mov r2,#$800
.clear: str r0,[r1],#4
        subs r2,r2,#4
        bne .clear
        ldi r0,irq
        ldi r1,$03007FFC
        str r0,[r1]

        ldi r0,font             ; the letters for the text and for the objects
        ldi r1,TILES+32*32
        bl letters
        ldi r0,font
        ldi r1,LETTERS+32*32
        bl letters
        ldi r0,MAP
        ldi r1,$00200020        ; spaces
        mov r2,#$800
.space: str r1,[r0],#4
        subs r2,r2,#4
        bne .space

        ldi r0,WHEEL            ; sixteen tiles, each of its own colour with a darker middle
        mov r1,#16
.tile:  mov r2,#0
.dot:   and r3,r2,#$24
        cmp r3,#$24
        orr r4,r1,r1,lsl #8
        moveq r4,#0
        strh r4,[r0],#2
        add r2,r2,#2
        cmp r2,#64
        bne .dot
        add r1,r1,#1
        cmp r1,#32
        bne .tile
        ldi r0,WHEELS           ; the map: diagonals
        mov r1,#0
.map:   add r2,r1,r1,lsr #4
        and r2,r2,#15
        add r3,r2,#1
        and r3,r3,#15
        orr r2,r2,r3,lsl #8
        strh r2,[r0],#2
        add r1,r1,#2
        cmp r1,#256
        bne .map
        ldi r0,colors
        ldi r1,PALETTE
        mov r2,#64
        bl halves
        ldi r0,colors+2
        ldi r1,PALETTE+$200
        mov r2,#4
        bl halves

        ldi r0,OAM              ; hides all objects
        mov r1,#$200
        mov r2,#128
.hide:  str r1,[r0],#8
        subs r2,r2,#1
        bne .hide
        ldi r0,objects
        ldi r1,OAM
        mov r3,#7
.object: ldrh r2,[r0],#2
        strh r2,[r1],#2
        ldrh r2,[r0],#2
        strh r2,[r1],#2
        ldrh r2,[r0],#2
        strh r2,[r1],#4
        subs r3,r3,#1
        bne .object

        ldi r0,$1F00            ; the text over the wheel
        strh r0,[r12,#8]
        ldi r0,$1E8B
        strh r0,[r12,#12]
        ldi r0,$2440            ; half transparent objects over the wheel and the ground
        strh r0,[r12,#$50]
        ldi r0,$060E
        strh r0,[r12,#$52]
        ldi r0,$1541            ; the second kind of picture: text, a wheel and objects
        str r0,[r12]

        mov r0,#0
        ldi r1,title
        bl say
        bl rams
        bl video
        bl numbers
        bl bios
        bl copies
        ldi r0,shades           ; the first of the four transfers can't read from the cartridge
        ldi r1,SHADES
        mov r2,#320
        bl halves
        bl counts
        bl battery

        mov r0,#9
        ldi r1,held
        bl say
forever: bl picture
        ldi r9,VARS
        bl voices
        bl buttons
        b forever

; ---- the rows

rams:   push lr
        ldi r0,FIRST
        ldi r1,$03007E00
        bl fill
        moveq r0,#1
        beq .slow
        mov r0,#1
        ldi r1,ramfast
        bl say
        b .end
.slow:  ldi r0,WORK
        ldi r1,WORK+$40000
        bl fill
        ldi r1,ramgood
        ldine r1,ramslow
        mov r0,#1
        bl say
.end:   pop pc

; from r0 to r1: every word its address turned about, then read again. Equal if it is good.
fill:   mov r2,r0
        ldi r4,$A5C3691E
.write: eor r3,r2,r4
        str r3,[r2],#4
        cmp r2,r1
        bne .write
        mov r2,r0
.read:  ldr r3,[r2]
        eor r5,r2,r4
        cmp r3,r5
        movne pc,lr
        add r2,r2,#4
        cmp r2,r1
        bne .read
        mov pc,lr

video:  push lr
        ldi r0,TILES+$4000      ; the tiles that nothing uses
        mov r1,#0
.write: eor r2,r1,r1,lsl #7
        strh r2,[r0,#0]
        add r0,r0,#2
        add r1,r1,#1
        cmp r1,#$1000
        bne .write
        ldi r0,TILES+$4000
        mov r1,#0
.read:  eor r2,r1,r1,lsl #7
        mov r2,r2,lsl #16
        ldrh r3,[r0],#2
        cmp r3,r2,lsr #16
        bne .bad
        add r1,r1,#1
        cmp r1,#$1000
        bne .read
        ldi r0,TILES+$4000
        mov r2,#$5A
        strb r2,[r0,#1]         ; a byte: both halves
        ldrh r3,[r0]
        orr r2,r2,r2,lsl #8
        cmp r3,r2
        bne .bad
        ldi r0,OAM+$3F0         ; and to the objects' RAM: none
        ldrh r2,[r0]
        strb r1,[r0]
        ldrh r3,[r0]
        cmp r3,r2
.bad:   ldi r1,videogood
        ldine r1,videobad
        mov r0,#2
        bl say
        pop pc

numbers: push lr
        ldi r0,$89ABCDEF
        ldi r1,$FEDCBA98
        umull r2,r3,r0,r1
        smlal r2,r3,r1,r0
        eor r4,r2,r3
        mov r5,#36
        movs r6,r0,lsl r5       ; past the end: nothing left
        addeq r4,r4,#1
        mov r5,#32
        movs r6,r1,lsr r5       ; the last bit goes into the carry
        adc r4,r4,#0
        ldi r0,halves_sum+1     ; in Thumb code
        ldi r1,colors
        mov r2,#32
        mov lr,pc
        bx r0
        eor r7,r4,r0
        ldi r1,cpusays
        mov r0,#3
        bl say
        mov r0,r7
        mov r2,#8
        bl hex
        pop pc

bios:   push lr
        ldi r0,-1000
        mov r1,#7
        swi $060000             ; -142, the rest -6, and 142
        ldi r4,-142
        cmp r0,r4
        ldieq r4,-6
        cmpeq r1,r4
        cmpeq r3,#142
        bne .bad
        ldi r0,1000000
        swi $080000
        cmp r0,#1000
        bne .bad
        ldi r0,font             ; 256 words
        ldi r1,WORK
        ldi r2,$80
        swi $0C0000
        ldi r0,font
        ldi r1,WORK
        mov r2,#$200
.same:  ldr r3,[r0],#4
        ldr r4,[r1],#4
        cmp r3,r4
        bne .bad
        subs r2,r2,#4
        bne .same
        cmp r2,#0
.bad:   ldi r1,biosgood
        ldine r1,biosbad
        mov r0,#4
        bl say
        pop pc

copies: push lr
        mov r0,#0
        ldi r3,IO+$10C          ; the last timer counts cycles
        str r0,[r3]
        ldi r0,$08000000
        str r0,[r12,#$D4]
        ldi r0,WORK
        str r0,[r12,#$D8]
        ldi r1,$84000100
        mov r0,#$800000
        str r0,[r3]
        str r1,[r12,#$DC]
        ldrh r7,[r3]
        mov r0,#0
        str r0,[r3]
        ldi r0,$08000000
        ldi r1,WORK
        mov r2,#$400
.same:  ldr r3,[r0],#4
        ldr r4,[r1],#4
        cmp r3,r4
        bne .bad
        subs r2,r2,#4
        bne .same
        cmp r2,#0
.bad:   ldi r1,copygood
        ldine r1,copybad
        mov r0,#5
        bl say
        mov r0,r7
        mov r2,#4
        bl hex
        pop pc

counts: push lr
        ldi r0,$6438            ; line 100, each line, each picture
        strh r0,[r12,#4]
        ldi r0,IO+$108          ; every 28096 cycles
        ldi r1,$00C1FE49
        str r1,[r0]
        ldi r3,IO+$200
        ldi r0,$27
        strh r0,[r3]
        mov r0,#1
        strh r0,[r3,#8]
        swi $050000
        ldi r9,VARS
        mov r0,#0
        str r0,[r9,#TIMES]
        str r0,[r9,#LINES]
        str r0,[r9,#MATCHES]
        mov r8,#16
.wait:  bl picture
        subs r8,r8,#1
        bne .wait
        ldr r4,[r9,#TIMES]
        ldr r5,[r9,#LINES]
        ldr r6,[r9,#MATCHES]
        ldi r0,IO+$108
        mov r1,#0
        str r1,[r0]
        mov r0,#8               ; from here on the pictures alone
        strh r0,[r12,#4]
        mov r0,#6
        ldi r1,irqsays
        bl say
        mov r0,r4
        mov r2,#4
        bl hex
        ldi r1,blank
        bl more
        mov r0,r5
        mov r2,#4
        bl hex
        ldi r1,blank
        bl more
        mov r0,r6
        mov r2,#4
        bl hex
        pop pc

battery: push lr
        ldi r0,SAVED+$100
        mov r1,#0
.write: eor r2,r1,r1,lsr #3
        eor r2,r2,#$5A
        strb r2,[r0,r1]
        add r1,r1,#1
        cmp r1,#$1000
        bne .write
        mov r1,#0
.read:  eor r2,r1,r1,lsr #3
        eor r2,r2,#$5A
        and r2,r2,#$FF
        ldrb r3,[r0,r1]
        cmp r3,r2
        bne .bad
        add r1,r1,#1
        cmp r1,#$1000
        bne .read
        ldi r0,SAVED+$8100      ; the same again behind it
        ldrb r3,[r0]
        cmp r3,#$5A
.bad:   ldi r1,savegood
        ldine r1,savebad
        mov r0,#7
        bl say
        pop pc

; a voice every twelve pictures
voices: push lr
        ldr r0,[r9,#FRAMES]
        cmp r0,#1
        bne .running
        mov r1,#$80
        strh r1,[r12,#$84]
        ldi r1,$FF77
        strh r1,[r12,#$80]
        ldi r1,$0B06            ; the old voices in full, and the first samples on both sides by the first timer
        strh r1,[r12,#$82]
        ldi r2,wave             ; sixteen samples of the wave voice
        ldr r1,[r2]
        str r1,[r12,#$90]
        ldr r1,[r2,#4]
        str r1,[r12,#$94]
        ldr r1,[r2,#8]
        str r1,[r12,#$98]
        ldr r1,[r2,#12]
        str r1,[r12,#$9C]
        ldi r1,SAMPLES
        mov r3,#0
.sample: and r0,r3,#15
        ldrb r0,[r2,r0]
        eor r0,r0,#$80
        strb r0,[r1],#1
        add r3,r3,#1
        cmp r3,#$200
        bne .sample
        ldr r0,[r9,#FRAMES]
.running: cmp r0,#10
        bne .second
        ldi r1,$F1BF0025        ; the first square, which rises
        strh r1,[r12,#$60]
        mov r1,r1,lsr #16
        strh r1,[r12,#$62]
        ldi r1,$8500
        strh r1,[r12,#$64]
.second: cmp r0,#22
        bne .third
        ldi r1,$F27F
        strh r1,[r12,#$68]
        ldi r1,$8600
        strh r1,[r12,#$6C]
.third: cmp r0,#34
        bne .fourth
        mov r1,#$C0
        strh r1,[r12,#$70]
        ldi r1,$2000
        strh r1,[r12,#$72]
        ldi r1,$8600
        strh r1,[r12,#$74]
.fourth: cmp r0,#46
        bne .fifth
        mov r1,#0
        strh r1,[r12,#$70]
        ldi r1,$F200
        strh r1,[r12,#$78]
        ldi r1,$8044
        strh r1,[r12,#$7C]
.fifth: cmp r0,#58
        blt .end
        cmp r0,#74
        bge .quiet
        mov r1,#0               ; the samples start again with every picture
        str r1,[r12,#$C4]
        ldi r1,SAMPLES
        str r1,[r12,#$BC]
        ldi r1,IO+$A0
        str r1,[r12,#$C0]
        ldi r1,$B6400004
        str r1,[r12,#$C4]
        ldi r1,$0080FC00        ; 16384 a second
        ldi r2,IO+$100
        str r1,[r2]
        b .end
.quiet: bne .end
        mov r1,#0
        str r1,[r12,#$C4]
        strh r1,[r12,#$84]
        mov r0,#8
        ldi r1,voicesdone
        bl say
.end:   pop pc

buttons: push lr
        ldi r0,IO+$130
        ldrh r0,[r0]
        ldi r1,$3FF
        eor r0,r0,r1
        ldr r2,[r9,#SEEN]
        orr r2,r2,r0
        str r2,[r9,#SEEN]
        cmp r2,r1
        bne .some
        mov r0,#9
        ldi r1,allheld
        bl say
        b .end
.some:  mov r4,r2
        mov r0,#9
        ldi r1,held
        bl say
        mov r0,r4
        mov r2,#3
        bl hex
.end:   pop pc

; ---- a picture: the BIOS waits for it, then turns the wheel and the letters

picture: push r4,r9,lr
        swi $050000
        ldi r9,VARS
        ldr r4,[r9,#FRAMES]
        add r4,r4,#1
        str r4,[r9,#FRAMES]
        mov r1,#0               ; a colour for each line
        str r1,[r12,#$B8]
        ldi r1,SHADES
        str r1,[r12,#$B0]
        ldi r1,PALETTE
        str r1,[r12,#$B4]
        ldi r1,$A2400001
        str r1,[r12,#$B8]

        ldi r1,$4000            ; the wheel's middle at its place on the panel, half as large
        str r1,[r9,#ROUND]
        str r1,[r9,#ROUND+4]
        ldi r1,$00800038
        str r1,[r9,#ROUND+8]
        ldi r1,$02000200
        str r1,[r9,#ROUND+12]
        mov r1,r4,lsl #8
        str r1,[r9,#ROUND+16]
        add r0,r9,#ROUND
        add r1,r12,#$20
        mov r2,#1
        swi $0E0000

        ldi r1,$00800080        ; and the letters twice as large, the other way
        str r1,[r9,#TURN]
        rsb r1,r4,#0
        mov r1,r1,lsl #25
        mov r1,r1,lsr #16
        str r1,[r9,#TURN+4]
        add r0,r9,#TURN
        ldi r1,OAM+6
        mov r2,#1
        mov r3,#8
        swi $0F0000
        pop r4,r9,pc

; ---- interrupts: the BIOS has put r0 to r3, r12 and lr away, and r0 is IO

irq:    add r1,r0,#$200
        ldr r2,[r1]
        and r2,r2,r2,lsr #16
        strh r2,[r1,#2]
        ldi r1,$03007FF8        ; for the BIOS, which waits
        ldrh r3,[r1]
        orr r3,r3,r2
        strh r3,[r1]
        ldi r1,VARS
        tst r2,#2
        ldrne r3,[r1,#LINES]
        addne r3,r3,#1
        strne r3,[r1,#LINES]
        tst r2,#4
        ldrne r3,[r1,#MATCHES]
        addne r3,r3,#1
        strne r3,[r1,#MATCHES]
        tst r2,#$20
        ldrne r3,[r1,#TIMES]
        addne r3,r3,#1
        strne r3,[r1,#TIMES]
        bx lr

; ---- text

; row r0 is the words at r1
say:    ldi r10,MAP+2
        add r10,r10,r0,lsl #6
        ldi r11,LOG
        add r11,r11,r0,lsl #5
        mov r2,#10
        strb r2,[r11],#1
more:   ldrb r2,[r1],#1
        cmp r2,#0
        moveq pc,lr
        strh r2,[r10],#2
        strb r2,[r11],#1
        b more

; the lowest r2 digits of r0
hex:    rsb r1,r2,#8
        mov r1,r1,lsl #2
        mov r0,r0,lsl r1
.digit: mov r1,r0,lsr #28
        cmp r1,#10
        addlt r1,r1,#48
        addge r1,r1,#55
        strh r1,[r10],#2
        strb r1,[r11],#1
        mov r0,r0,lsl #4
        subs r2,r2,#1
        bne .digit
        mov pc,lr

; 64 letters at r0, a bit for each dot, to tiles at r1
letters: mov r2,#$200
.line:  ldrb r3,[r0],#1
        mov r4,#0
        mov r5,#8
.dot:   mov r4,r4,lsl #4
        tst r3,#1
        orrne r4,r4,#1
        mov r3,r3,lsr #1
        subs r5,r5,#1
        bne .dot
        str r4,[r1],#4
        subs r2,r2,#1
        bne .line
        mov pc,lr

halves: ldrh r3,[r0],#2
        strh r3,[r1],#2
        subs r2,r2,#2
        bne halves
        mov pc,lr

        cpu thumb
; the sum of r2 halfwords at r1, each time turned by three
halves_sum: push r4,lr
        mov r0,#0
        mov r4,#3
.next:  ldrh r3,[r1,#0]
        ror r0,r4
        add r0,r0,r3
        add r1,#2
        sub r2,#1
        bne .next
        ldr r3,.other
        eor r0,r3
        bl .back
        pop r4
        pop r3
        bx r3
.back:  neg r0,r0
        bx lr
        align 4
.other: db $78,$56,$34,$12

        cpu arm7tdmi
        align 4
colors: dw $1000,$7FFF,$03FF,$001F      ; the ground, the text, and the letters among the objects
        ds 24
        dw $001F,$00FF,$01FF,$02FF,$03FF,$03F7,$03EF,$03E7
        dw $03E0,$1FE0,$3FE0,$7FE0,$7EE0,$7DE0,$7C1F,$3C1F
objects: dw $0760,$0070,$0056,$0768,$007C,$0049  ; the letters, each an object of its own
        dw $0760,$0088,$0054,$0768,$0094,$0052
        dw $0760,$00A0,$0049,$0768,$00AC,$004E
        dw $0760,$00B8,$0045
        align 4
wave:   db $01,$23,$45,$67,$89,$AB,$CD,$EF,$FE,$DC,$BA,$98,$76,$54,$32,$10
shades:
        dw $1000,$1000,$1000,$1000,$1000,$1000,$1000,$1000,$1000,$1000,$1400,$1400,$1400,$1400,$1400,$1400
        dw $1400,$1400,$1400,$1400,$1800,$1800,$1800,$1800,$1800,$1800,$1800,$1800,$1800,$1800,$1C00,$1C00
        dw $1C00,$1C00,$1C00,$1C00,$1C00,$1C00,$1C00,$1C00,$2000,$2000,$2000,$2000,$2000,$2000,$2000,$2000
        dw $2000,$2000,$2400,$2400,$2400,$2400,$2400,$2400,$2400,$2400,$2400,$2400,$2800,$2800,$2800,$2800
        dw $2800,$2800,$2800,$2800,$2800,$2800,$2C00,$2C00,$2C00,$2C00,$2C00,$2C00,$2C00,$2C00,$2C00,$2C00
        dw $3000,$3000,$3000,$3000,$3000,$3000,$3000,$3000,$3000,$3000,$3400,$3400,$3420,$3420,$3420,$3420
        dw $3420,$3420,$3420,$3420,$3820,$3820,$3820,$3820,$3840,$3840,$3840,$3840,$3840,$3840,$3C40,$3C40
        dw $3C40,$3C40,$3C40,$3C40,$3C60,$3C60,$3C60,$3C60,$4060,$4060,$4060,$4060,$4060,$4060,$4060,$4060
        dw $4080,$4080,$4480,$4480,$4480,$4480,$4480,$4480,$4480,$4480,$4480,$4480,$48A0,$48A0,$48A0,$48A0
        dw $48A0,$48A0,$48A0,$48A0,$48A0,$48A0,$4CA0,$4CA0,$4CC0,$4CC0,$4CC0,$4CC0,$4CC0,$4CC0,$4CC0,$4CC0
        db "SRAM_V113",0        ; how Nintendo's library says what the cartridge has
title:  db "VITRINE TEST GAMEBOY ADVANCE",0
ramgood: db "RAM GOOD",0
ramfast: db "FAST RAM FAULT",0
ramslow: db "SLOW RAM FAULT",0
videogood: db "VIDEO RAM GOOD",0
videobad: db "VIDEO RAM FAULT",0
cpusays: db "PROCESSOR ",0
biosgood: db "BIOS GOOD",0
biosbad: db "BIOS FAULT",0
copygood: db "TRANSFER GOOD ",0
copybad: db "TRANSFER FAULT ",0
irqsays: db "INTERRUPTS ",0
blank:  db " ",0
savegood: db "CARTRIDGE RAM GOOD",0
savebad: db "CARTRIDGE RAM FAULT",0
voicesdone: db "VOICES DONE",0
held:   db "KEYS ",0
allheld: db "ALL KEYS SEEN",0
        align 4
        include "../common/font.asm"
