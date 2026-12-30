; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; Our own ROM for the Bandai Pippin. It looks at the PowerPC 603 (whole numbers, floating point, its exceptions, block
; registers and page table), the DMA channels and the interrupt controller, plays a tone, reads a disc's sector and plays
; its sound, and says on the screen what it found. Then it counts frames.
;
; It is 16K, 256 times over in the ROM's 4M, so that both the reset at FFF00100 and the exceptions fall into it.
;
; r31: the font. r30: where the next letter goes. r29: the line's beginning. r26, r25: what was looked at, what was wrong.
; r24: interrupts of the decrementer, r23: of the DMA channel, r22: page table misses, r21: system calls.
        cpu ppc
        org $FFF00000
VRAM    equ $F0000000
VIDEO   equ $F0800000
COLOURS equ $F1000000
PCIADDR equ $F2800000
PCIDATA equ $F2C00000
IO      equ $F3000000
SOUNDDMA equ IO+$8800
SOUND   equ IO+$14000
MESH    equ IO+$18000
LINE    equ 640
COMMANDS equ $10000             ; in RAM: a DMA channel's program
TONE    equ $11000
BLOCK   equ $12000
FLOATS  equ $13000

        ds 256,0
        org $FFF00100
        b main

; An interrupt from Grand Central: only the sound's channel is let through.
        org $FFF00500
        mtsprg0 r3
        mtsprg1 r4
        mfcr r3
        mtsprg2 r3
        ldi r4,IO+$20
        lwbrx r3,0,r4           ; which
        ldi r4,IO+$28
        stwbrx r3,0,r4          ; and off again
        addi r23,r23,1
        mfsprg2 r3
        mtcrf 255,r3
        mfsprg0 r3
        mfsprg1 r4
        rfi
        org $FFF00700           ; a trap or an unknown instruction: over it
        mtsprg0 r3
        mfsrr0 r3
        addi r3,r3,4
        mtsrr0 r3
        mfsprg0 r3
        addi r21,r21,16
        rfi
        org $FFF00900
        addi r24,r24,1
        rfi
        org $FFF00C00
        addi r21,r21,1
        rfi
; The page table's misses: 90000000 and on is made to be 00000000 and on.
        org $FFF01100
miss:   mfdmiss r0
        rlwinm r1,r0,0,4,19
        ori r1,r1,$0182         ; used, changed, to be read and written
        mtrpa r1
        tlbld r0
        mfsrr1 r1
        mtcrf $80,r1
        addi r22,r22,1
        rfi
        org $FFF01200
        b miss

        org $FFF01400
main:   ldi r3,$0000CC00        ; both caches, cleared first
        mtspr 1008,r3
        ldi r3,$0000C000
        mtspr 1008,r3
        isync
        li r21,0
        li r22,0
        li r23,0
        li r24,0
        li r25,0
        li r26,0
        ldi r31,letters-256
        li r4,$2040             ; floating point, exceptions from the ROM
        mtmsr r4
        isync

; ---- the picture: 640 x 480 in 256 colours ----
        ldi r5,VIDEO
        lwz r3,$68(r5)          ; what the switch at the back says
        srwi r3,r3,29
        ldi r6,timing
        li r7,8
.video: lwz r8,0(r6)
        lwz r9,4(r6)
        stwx r9,r5,r8
        addi r6,r6,8
        addi r7,r7,-1
        cmpwi r7,0
        bne .video
        cmpwi r3,6
        beq .monitor
        ldi r8,778<<20
        stw r8,$40(r5)
        cmpwi r3,5
        beq .monitor
        ldi r8,942<<20
        stw r8,$40(r5)
        ldi r8,625<<20
        stw r8,$64(r5)
.monitor:
        ldi r6,COLOURS
        ldi r7,colours
        li r8,8
        mtctr r8
.colour: lwz r9,0(r7)
        stw r9,0(r6)
        addi r7,r7,4
        addi r6,r6,4
        bdnz .colour
        ldi r6,VRAM-4
        ldi r7,LINE*480/4
        mtctr r7
        li r8,0
.clear: stwu r8,4(r6)
        bdnz .clear
        ldi r7,$01000000
        stw r7,$20(r5)
        ldi r29,VRAM+LINE*24+32
        mr r30,r29
        ldi r3,title
        bl text
        bl line
        bl line

; ---- whole numbers ----
        ldi r5,$12345678
        ldi r6,$89ABCDEF
        add r3,r5,r6
        ldi r4,$9BE02467
        bl check
        subf r3,r5,r6
        ldi r4,$77777777
        bl check
        mullw r3,r5,r6
        ldi r4,($12345678*$89ABCDEF)&$FFFFFFFF
        bl check
        mulhwu r3,r5,r6
        ldi r4,($12345678*$89ABCDEF)>>32
        bl check
        mulhw r3,r5,r6
        ldi r4,(($12345678*($89ABCDEF-$100000000))>>32)&$FFFFFFFF
        bl check
        divwu r3,r6,r5
        li r4,7
        bl check
        divw r3,r6,r5
        li r4,-6
        bl check
        li r3,-1
        addic r3,r3,1           ; carries
        li r3,5
        addze r3,r3
        li r4,6
        bl check
        subfc r3,r6,r5          ; borrows
        li r3,9
        subfe r3,r3,r3
        li r4,-1
        bl check
        rlwinm r3,r5,8,16,27
        ldi r4,$7810
        bl check
        rlwimi r3,r6,4,28,31
        ldi r4,$7818
        bl check
        li r7,33
        slw r3,r5,r7
        li r4,0
        bl check
        sraw r3,r6,r7
        li r4,-1
        bl check
        srawi r3,r6,12
        ldi r4,$FFF89ABC
        bl check
        cntlzw r3,r5
        li r4,3
        bl check
        extsb r3,r6
        li r4,-17
        bl check
        nand r3,r5,r6
        ldi r4,~($12345678&$89ABCDEF)&$FFFFFFFF
        bl check
        eqv r3,r5,r6
        ldi r4,~($12345678^$89ABCDEF)&$FFFFFFFF
        bl check
        cmpw cr3,r5,r6          ; greater with a sign, less without
        cmplw cr4,r5,r6
        crand 31,13,16
        mfcr r3
        rlwinm r3,r3,0,31,31
        li r4,1
        bl check
        li r7,10                ; a loop with the counter
        mtctr r7
        li r3,0
.loop:  addi r3,r3,3
        bdnz .loop
        li r4,30
        bl check
; memory: strings, several registers, words the other way round, and one that isn't at a word
        ldi r7,BLOCK
        stw r5,0(r7)
        stw r6,4(r7)
        lwz r3,3(r7)
        ldi r4,$7889ABCD
        bl check
        lwbrx r3,0,r7
        ldi r4,$78563412
        bl check
        lhbrx r3,0,r7
        li r4,$3412
        bl check
        lha r3,4(r7)
        ldi r4,$FFFF89AB
        bl check
        lswi r8,r7,7
        mr r3,r9
        ldi r4,$89ABCD00
        bl check
        stmw r24,32(r7)
        lwz r3,60(r7)
        mr r4,r31
        bl check
        lwarx r8,0,r7
        stwcx. r6,0,r7
        mfcr r3
        srwi r3,r3,29
        li r4,1
        bl check
        stwcx. r5,0,r7          ; not twice
        mfcr r3
        srwi r3,r3,29
        li r4,0
        bl check
        ldi r7,$01000000        ; the second bank
        stw r5,0(r7)
        lwz r3,0(r7)
        mr r4,r5
        bl check
        ldi r3,sayscpu
        bl report

; ---- floating point ----
        ldi r7,numbers
        ldi r8,FLOATS
        lfd f1,0(r7)            ; 1
        lfd f2,8(r7)            ; 3
        lfd f3,16(r7)           ; -2.5
        lfs f4,24(r7)           ; 0.1 as a single
        fdiv f5,f1,f2
        stfd f5,0(r8)
        lwz r3,0(r8)
        ldi r4,$3FD55555
        bl check
        lwz r3,4(r8)
        ldi r4,$55555555
        bl check
        fdivs f5,f1,f2
        stfs f5,0(r8)
        lwz r3,0(r8)
        ldi r4,$3EAAAAAB
        bl check
        fmadd f5,f2,f3,f1       ; 3 x -2.5 + 1
        stfd f5,0(r8)
        lwz r3,0(r8)
        ldi r4,$C01A0000
        bl check
        fmul f5,f4,f2
        stfd f5,0(r8)
        lwz r3,0(r8)
        ldi r4,$3FD33333
        bl check
        lwz r3,4(r8)
        ldi r4,$38000000
        bl check
        fctiwz f5,f3
        stfiwx f5,0,r8
        lwz r3,0(r8)
        li r4,-2
        bl check
        fctiw f5,f3             ; to the even one
        stfiwx f5,0,r8
        lwz r3,0(r8)
        li r4,-2
        bl check
        fsub f6,f1,f1
        fdiv f5,f6,f6           ; not a number
        fcmpu cr5,f5,f1
        mfcr r3
        rlwinm r3,r3,24,28,31
        li r4,1
        bl check
        stfd f5,0(r8)
        lwz r3,0(r8)
        ldi r4,$7FF80000
        bl check
        fsel f5,f3,f1,f2
        stfs f5,0(r8)
        lwz r3,0(r8)
        ldi r4,$40400000
        bl check
        ldi r3,saysfloat
        bl report

; ---- exceptions and translation ----
        sc
        long 0                  ; no instruction
        mr r3,r21
        li r4,17
        bl check
        ldi r3,$80000002        ; a block: 8000xxxx is 0000xxxx
        mtdbat0u r3
        li r3,2
        mtdbat0l r3
        li r3,0
        mtdbat1u r3
        mtdbat2u r3
        mtdbat3u r3
        ldi r3,$20000123
        mtsr 9,r3
        ldi r7,$90000000        ; what the tables held is unknown
        li r8,32
        mtctr r8
.forget: tlbie r7
        addi r7,r7,$1000
        bdnz .forget
        ldi r8,BLOCK+$80000000
        ldi r9,BLOCK+$90000000
        mfmsr r10
        ori r11,r10,$10
        mtmsr r11
        isync
        lwz r12,4(r8)
        lwz r13,4(r9)
        stw r5,8(r9)
        lwz r14,8(r8)
        mtmsr r10
        isync
        mr r3,r12
        mr r4,r6
        bl check
        mr r3,r13
        mr r4,r6
        bl check
        mr r3,r14
        mr r4,r5
        bl check
        mr r3,r22
        li r4,1                 ; the page is found once
        bl check
        li r3,2000              ; the decrementer
        mtdec r3
        mfmsr r10
        ori r11,r10,$8000
        mtmsr r11
.dec:   cmpwi r24,0
        beq .dec
        mtmsr r10
        mr r3,r24
        li r4,1
        bl check
        ldi r3,saystraps
        bl report

; ---- Grand Central: a DMA channel that plays a tone ----
        ldi r7,PCIADDR
        ldi r8,PCIDATA
        ldi r3,$2810
        stw r3,0(r7)
        ldi r3,IO
        stwbrx r3,0,r8
        lwbrx r4,0,r8
        bl check
        ldi r3,$2804
        stw r3,0(r7)
        li r3,6
        stwbrx r3,0,r8
        ldi r7,TONE-2           ; 100 pairs: 441 a second on the left, 882 on the right
        li r8,100
        mtctr r8
        li r9,0
.tone:  li r10,$1800
        cmpwi r9,50
        blt .left
        li r10,-$1800
.left:  sthu r10,2(r7)
        li r10,$1800
        mr r11,r9
        cmpwi r11,50
        blt .half
        addi r11,r11,-50
.half:  cmpwi r11,25
        blt .right
        li r10,-$1800
.right: sthu r10,2(r7)
        addi r9,r9,1
        bdnz .tone
        ldi r7,COMMANDS-4
        ldi r8,program-4
        li r9,16
        mtctr r9
.copy:  lwzu r10,4(r8)
        stwu r10,4(r7)
        bdnz .copy
        ldi r7,COMMANDS         ; the program's words have their low byte first
        li r9,16
        mtctr r9
.turn:  lwz r10,0(r7)
        stwbrx r10,0,r7
        addi r7,r7,4
        bdnz .turn
        ldi r7,SOUND+$10
        ldi r3,$1000            ; not mute
        stwbrx r3,0,r7
        ldi r3,$2000            ; as loud as it goes
        stwbrx r3,0,r7
        ldi r7,IO+$24
        li r3,$100
        stwbrx r3,0,r7
        ldi r7,SOUNDDMA
        ldi r3,COMMANDS
        li r8,$0C
        stwbrx r3,r7,r8
        ldi r3,$80008000
        stwbrx r3,0,r7
        mfmsr r10
        ori r11,r10,$8000
        mtmsr r11
.first: cmpwi r23,2
        blt .first
        mtmsr r10
        ldi r7,BLOCK+$100       ; what the channel itself wrote
        lwbrx r3,0,r7
        ldi r4,$600DDA7A
        bl check
        ldi r3,saysdma
        bl report

; ---- a disc ----
        li r15,8                ; the drive says "new disc" at first
.ready: ldi r3,cdtest
        bl command
        bl status
        cmpwi r3,0
        beq .read
        addi r15,r15,-1
        cmpwi r15,0
        bne .ready
        ldi r3,saysnodisc
        bl text
        bl line
        b forever
.read:  ldi r3,cdread
        bl command
        ldi r7,MESH
        li r8,0
        stb r8,0(r7)
        li r8,8
        stb r8,$10(r7)
        li r8,6                 ; data in
        stb r8,$30(r7)
        ldi r9,BLOCK-1
        li r8,2048
        mtctr r8
.byte:  lbz r8,$60(r7)
        cmpwi r8,0
        beq .byte
        lbz r8,$20(r7)
        stbu r8,1(r9)
        bdnz .byte
        bl wait
        bl status
        ldi r9,BLOCK-4          ; the last word is what the others come to
        li r8,511
        mtctr r8
        li r3,0
.sum:   lwzu r8,4(r9)
        add r3,r3,r8
        bdnz .sum
        lwz r4,4(r9)
        bl check
        ldi r3,cdplay
        bl command
        bl status
        li r4,0
        bl check
        ldi r3,saysdisc
        bl report

; ---- frames ----
forever:
        bl line
        ldi r3,saysframes
        bl text
        mr r19,r30
        li r18,0
.frame: ldi r5,VIDEO
        ldi r6,$20000000
        stw r6,$80(r5)
.blank: lwz r3,$78(r5)
        and. r3,r3,r6
        beq .blank
        addi r18,r18,1
        mr r30,r19
        mr r3,r18
        bl number
        b .frame

; ---- the SCSI bus, a step at a time ----
; The command at r3 (its length, then its bytes), as far as the target's having it.
command: mflr r17
        ldi r7,MESH
        li r8,3
        stb r8,$C0(r7)
        li r8,25
        stb r8,$F0(r7)
        li r8,1                 ; arbitrate
        bl step
        li r8,2                 ; select
        bl step
        li r8,0
        stb r8,$10(r7)
        lbz r8,0(r3)
        stb r8,0(r7)
        mtctr r8
        li r8,7
        stb r8,$A0(r7)
        li r8,3
        stb r8,$30(r7)
.put:   lbzu r8,1(r3)
        stb r8,$20(r7)
        bdnz .put
        bl wait
        mtlr r17
        blr
; The status in r3, and the bus free again.
status: mflr r17
        ldi r7,MESH
        li r8,1
        stb r8,0(r7)
        li r8,0
        stb r8,$10(r7)
        li r8,4
        bl step
        lbz r3,$20(r7)
        li r8,1
        stb r8,0(r7)
        li r8,8
        bl step
        lbz r8,$20(r7)
        li r8,9
        bl step
        mtlr r17
        blr
; One command of the chip.
step:   li r9,7
        stb r9,$A0(r7)
        stb r8,$30(r7)
wait:   lbz r9,$A0(r7)
        cmpwi r9,0
        beq wait
        li r9,7
        stb r9,$A0(r7)
        blr

; ---- what was found ----
; Counts r3, which should be r4.
check:  addi r26,r26,1
        cmpw r3,r4
        beqlr
        addi r25,r25,1
        blr
; The words at r3, how many were looked at and how many were wrong; then from the beginning.
report: mflr r16
        bl text
        mr r3,r26
        bl number
        ldi r3,sayswrong
        bl text
        mr r3,r25
        bl number
        bl line
        li r26,0
        li r25,0
        mtlr r16
        blr
line:   addi r29,r29,LINE*24
        mr r30,r29
        blr
; r3 as four digits
number: mflr r28
        slwi r10,r3,16
        li r11,4
.digit: rlwinm r10,r10,4,0,31
        rlwinm r3,r10,0,28,31
        cmpwi r3,10
        blt .low
        addi r3,r3,7
.low:   addi r3,r3,48
        bl letter
        addi r11,r11,-1
        cmpwi r11,0
        bne .digit
        mtlr r28
        blr
; the text at r3, as far as a nought
text:   mflr r28
        mr r10,r3
.next:  lbz r3,0(r10)
        cmpwi r3,0
        beq .done
        bl letter
        addi r10,r10,1
        b .next
.done:  mtlr r28
        blr
; A letter, each dot twice across and twice down.
letter: slwi r3,r3,3
        add r3,r3,r31
        mr r4,r30
        li r7,8
        mtctr r7
.row:   lbz r8,0(r3)
        addi r3,r3,1
        li r9,8
.dot:   rlwinm r12,r8,25,31,31
        mulli r12,r12,$0101
        sth r12,0(r4)
        sth r12,LINE(r4)
        addi r4,r4,2
        slwi r8,r8,1
        addi r9,r9,-1
        cmpwi r9,0
        bne .dot
        addi r4,r4,LINE*2-16
        bdnz .row
        addi r30,r30,16
        blr

        align 4
timing: long $34,144<<20,$3C,784<<20,$40,800<<20,$54,35<<20,$58,515<<20,$64,525<<20,$04,640<<20,$00,0
colours: long $10204000,$FFFFFF00,$FF000000,$00FF0000,$0000FF00,$FFFF0000,$00FFFF00,$FF00FF00
; The sound channel's program: the tone, with an interrupt, over and over; and a word stored before it.
program: long $40000004,BLOCK+$100,$600DDA7A,0
        long $00300190,TONE,0,0
        long $000C0190,TONE,COMMANDS+$10,0
        long $70000000,0,0,0
numbers: long $3FF00000,0,$40080000,0,$C0040000,0,$3DCCCCCD
cdtest: db 6,0,0,0,0,0,0
cdread: db 10,$28,0,0,0,0,4,0,0,1,0         ; a block of 2048 bytes
cdplay: db 10,$C8,$10,0,0,0,2,0,0,0,$80     ; the second track
title:  db "VITRINE PIPPIN TEST",0
sayscpu: db "PROCESSOR ",0
saysfloat: db "FLOATING POINT ",0
saystraps: db "EXCEPTIONS ",0
saysdma: db "DMA AND SOUND ",0
saysdisc: db "DISC ",0
saysnodisc: db "NO DISC",0
sayswrong: db " WRONG ",0
saysframes: db "FRAMES ",0
        align 4
letters: include "../common/font.asm"
