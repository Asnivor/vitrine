; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our own ROM for the Amigas: these 8K, over and over. It finds and tests the chip, slow and fast memory and what the
; expansion boards have, shows 32 colours and the half-bright ones, HAM, a copper list, sprites and AGA's 256 colours, then
; its text in high resolution, and tries the blitter, the CIAs, the clock, the disk drive's lines, Paula's four channels,
; the keyboard and the joysticks. The words are in ASCII from $1000 on, 80 to a row.
        cpu 68000
CIAA    equ $BFE001             ; the parts' registers are $100 apart
CIAB    equ $BFD000
HW      equ $DFF000
RTC     equ $DC0003
BOARD   equ $E80000
VARS    equ $800
CURSOR  equ VARS
FRAMES  equ VARS+4
SAVED   equ VARS+8
RESUME  equ VARS+12
PLANES  equ VARS+16             ; where the picture is, and from one plane to the next
STEP    equ VARS+20
CHIP    equ VARS+24
SLOW    equ VARS+28
SPOTS   equ VARS+32             ; not 0 while the sprites show
LATEST  equ VARS+36
RIGHT   equ VARS+52             ; the faults of the chip and the slow memory
WORDS   equ $1000
COLUMNS equ 80
COPPER  equ $2800
BUFFER  equ $3000
SPRITE  equ $3400
WAVE    equ $3800
STACK   equ $8000
SCREEN  equ $10000
COLOURS equ $20000
SLOWRAM equ $C00000
FAST    equ $200000

        org $FC0000
rom:    dwbe $1111              ; how a Kickstart begins
        jmp entry
        ds $D2-($-rom),0
entry:
start:  move.w #$2700,sr
        move.b #3,CIAA+$200     ; the ROM leaves the address 0, and the light is on
        move.b #0,CIAA
        move.w #$7FFF,HW+$9A
        move.w #$7FFF,HW+$9C
        move.w #$7FFF,HW+$96
        move.w #$F00,HW+$180    ; red until there is more to see

; ---- the chip memory: where does it begin again? ----
        move.l #$5AA5A55A,$100
        lea $40000,a1
.size:  clr.l $100(a1)
        cmp.l #$5AA5A55A,$100
        bne .sized
        move.l #$C33C3CC3,$100(a1)
        cmp.l #$C33C3CC3,$100(a1)
        bne .sized
        cmp.l #$5AA5A55A,$100
        bne .sized
        move.l a1,d0
        add.l d0,d0
        movea.l d0,a1
        cmpa.l #$200000,a1
        bne .size
.sized: lea 0,a0
        movea.l a1,a3
        moveq #0,d7
        move.l #516,d4
        lea .chip,a6
        bra ramtest
.chip:  move.w d7,d5
        moveq #0,d7

; ---- the slow memory, which the custom chips show through where there is none ----
        lea SLOWRAM,a1
.slow:  move.w #$7FFF,HW+$9A
        move.w #$8008,$9A(a1)   ; does this allow an interrupt?
        btst #3,HW+$1D
        bne .slowed
        adda.l #$40000,a1
        cmpa.l #$D80000,a1
        bne .slow
.slowed: movea.l a1,a5
        lea SLOWRAM,a0
        cmpa.l a0,a1
        beq .noslow
        lea .noslow,a6
        bra ramtest
.noslow: move.w #$7FFF,HW+$9A
        move.w #$7FFF,HW+$9C

        lea STACK,sp
        lea VARS,a0
.clear: clr.l (a0)+
        cmpa.l #WORDS,a0
        bne .clear
.blank: move.l #$20202020,(a0)+
        cmpa.l #WORDS+25*COLUMNS,a0
        bne .blank
        move.l a3,CHIP
        move.l a5,SLOW
        move.w d5,RIGHT
        move.w d7,RIGHT+2
        moveq #0,d7
        lea 8,a0
.vector: move.l #trouble,(a0)+  ; whatever goes wrong, whoever asked goes on elsewhere
        cmpa.l #$64,a0
        bne .vector
.others: move.l #ignored,(a0)+
        cmpa.l #$100,a0
        bne .others
        move.l #frame,$6C

; ---- 40 by 25 bars in up to eight planes, each a colour of its own ----
        lea COLOURS,a1
        moveq #0,d1             ; the plane
.plane: moveq #0,d2             ; the first colour of a row
        moveq #24,d5
.block: moveq #7,d4
.line:  move.w d2,d3
        moveq #39,d6
.byte:  btst d1,d3
        bne .on
        move.b #0,(a1)+
        bra .next
.on:    move.b #$FF,(a1)+
.next:  addq.w #1,d3
        dbra d6,.byte
        dbra d4,.line
        add.w #40,d2
        dbra d5,.block
        addq.w #1,d1
        cmp.w #8,d1
        bne .plane

        lea COPPER,a0           ; colour 0 changes at every fourth line
        move.w #$2C01,d0
        moveq #0,d1
.copper: move.w d0,(a0)+
        move.w #$FFFE,(a0)+
        move.w #$180,(a0)+
        move.w d1,(a0)+
        add.w #$0111,d1
        and.w #$0FFF,d1
        add.w #$0400,d0
        cmp.w #$F401,d0
        bne .copper
        move.w d0,(a0)+
        move.w #$FFFE,(a0)+
        move.l #$01800000,(a0)+
        move.l #$FFFFFFFE,(a0)+
        lea SPRITE,a0           ; eight pictures of sixteen lines, from the left to the right
        moveq #0,d1
.sprite: move.w d1,d0
        mulu #18,d0
        add.w #$5048,d0
        move.w d0,(a0)+
        move.w #$6000,(a0)+
        moveq #15,d2
.stripe: move.w #$F0F0,(a0)+
        move.w #$FF00,(a0)+
        dbra d2,.stripe
        clr.l (a0)+
        addq.w #1,d1
        cmp.w #8,d1
        bne .sprite

        move.w #$2C81,HW+$8E    ; 200 lines
        move.w #$F4C1,HW+$90
        move.l #0,HW+$108       ; nothing between the lines
        move.w #0,HW+$102
        move.w #$24,HW+$104
        move.l #COPPER,HW+$80
        move.w d0,HW+$88
        lea HW+$180,a0
        lea colours,a1
        moveq #15,d0
.colour: move.w (a1),d1
        move.w d1,32(a0)
        move.w (a1)+,(a0)+
        dbra d0,.colour
        moveq #15,d0
.finer: move.w d0,d1
        mulu #$0F1,d1
        move.w d1,(a0)+
        dbra d0,.finer
        move.l #COLOURS,PLANES
        move.l #8000,STEP
        move.w #1,SPOTS
        move.w #$38,HW+$92
        move.w #$D0,HW+$94
        move.w #$83E0,HW+$96    ; the copper, the blitter, the planes and the sprites
        move.w #$C020,HW+$9A
        move.w #$2000,sr
        lea modes,a3            ; 32 colours, half-bright, HAM, two playfields
.mode:  move.w (a3)+,d0
        beq .shown
        move.w d0,HW+$100
        moveq #20,d0
        bsr wait
        bra .mode
.shown: move.w HW+$7C,d0        ; Lisa's number
        cmp.b #$F8,d0
        bne .old
        moveq #0,d2             ; its 256 colours, in banks of 32
.bank:  move.w d2,d0
        lsl.w #8,d0
        lsl.w #5,d0
        move.w d0,HW+$106
        lea HW+$180,a0
        moveq #31,d3
.entry: move.w d2,d0
        lsl.w #5,d0
        add.w d3,d0
        mulu #$1B5,d0
        move.w d0,(a0)+
        dbra d3,.entry
        addq.w #1,d2
        cmp.w #8,d2
        bne .bank
        move.w #$0C00,HW+$106   ; (as it was)
        move.w #$0210,HW+$100
        moveq #40,d0
        bsr wait
.old:   move.w #0,HW+$100

; ---- the text: 640 dots, two planes, of which the second has only a pattern at the bottom ----
        lea SCREEN,a0
        move.w #7999,d0
.dark:  clr.l (a0)+
        dbra d0,.dark
        lea SCREEN+16000+180*80,a0
        moveq #0,d0
.pattern: move.w d0,(a0)+
        add.w #$0305,d0
        cmpa.l #SCREEN+32000,a0
        bne .pattern
        clr.w SPOTS
        moveq #1,d0             ; between two frames, or the sprites' last dots would stay
        bsr wait
        move.w #$00A0,HW+$96    ; neither copper nor sprites
        move.w #$0000,HW+$180
        move.w #$0FFF,HW+$182
        move.w #$0F80,HW+$184
        move.w #$00F8,HW+$186
        move.l #SCREEN,PLANES
        move.l #16000,STEP
        move.w #$3C,HW+$92
        move.w #$D4,HW+$94
        move.w #$A200,HW+$100

        lea t_title,a0
        moveq #0,d0
        bsr line
        lea t_chip,a0
        moveq #2,d0
        bsr line
        move.l CHIP,d0
        bsr hex8
        bsr space
        move.w RIGHT,d7
        bsr verdict
        lea t_slow,a0
        bsr print
        move.l SLOW,d0
        bsr hex8
        bsr space
        move.w RIGHT+2,d7
        bsr verdict
        bsr boards

        lea t_loops,a0
        moveq #4,d0
        bsr line
        bsr count
        lea t_caches,a0         ; a 68000 has no such register
        bsr print
        move.l #.none,RESUME
        move.l sp,SAVED
        move.l #$8001,d0
        dwbe $4E7B,$0002        ; movec d0,cacr
        bsr count
        moveq #0,d0
        dwbe $4E7B,$0002
        bra .chips
.none:  lea t_none,a0
        bsr print
.chips: lea t_agnus,a0
        bsr print
        move.w HW+$04,d0
        lsr.w #8,d0
        and.b #$7E,d0
        bsr hex2
        lea t_denise,a0
        bsr print
        move.w HW+$7C,d0
        bsr hex2

; ---- the blitter: a copy, a shift with a mask, and a line's worth of fill ----
        lea t_blitter,a0
        moveq #5,d0
        bsr line
        lea rom,a0              ; what it copies has to be in the chip memory
        lea BUFFER,a1
        moveq #127,d0
.source: move.l (a0)+,(a1)+
        dbra d0,.source
        move.w #$8040,HW+$96
        bsr blitted
        move.l #$09F00000,HW+$40
        move.l #$FFFFFFFF,HW+$44
        move.l #BUFFER,HW+$50
        move.l #SCREEN+8000,HW+$54
        move.l #0,HW+$64
        move.w #16*64+16,HW+$58
        bsr blitted
        lea BUFFER,a0
        lea SCREEN+8000,a1
        move.w #255,d1
.copied: move.w (a0)+,d0
        cmp.w (a1)+,d0
        beq .right
        addq.w #1,d7
.right: dbra d1,.copied
        move.l #$49F00000,HW+$40 ; four bits to the right
        move.l #BUFFER,HW+$50
        move.l #SCREEN+8000,HW+$54
        move.w #1*64+32,HW+$58
        bsr blitted
        lea BUFFER,a0
        lea SCREEN+8000,a1
        moveq #0,d2
        moveq #31,d1
.shift: swap d2
        move.w (a0)+,d2
        move.l d2,d0
        lsr.l #4,d0
        cmp.w (a1)+,d0
        beq .right2
        addq.w #1,d7
.right2: dbra d1,.shift
        lea SCREEN+8000,a0      ; the picture is there
        move.w #127,d0
.wipe:  clr.l (a0)+
        dbra d0,.wipe
        bsr verdict

; ---- a CIA's timer over a frame, the clock and the first drive's lines ----
        lea t_cia,a0
        bsr print
        moveq #1,d0
        bsr wait
        move.b #$FF,CIAA+$600
        move.b #$FF,CIAA+$700
        move.b #$11,CIAA+$F00
        moveq #1,d0
        bsr wait
        bsr timer
        move.w d0,d2
        moveq #1,d0
        bsr wait
        bsr timer
        sub.w d0,d2
        move.w d2,d0
        bsr hex4
        lea t_clock,a0
        bsr print
        lea RTC+48,a0           ; the years first
        moveq #11,d1
.digit: suba.l #4,a0
        move.b (a0),d0
        bsr hex1
        dbra d1,.digit
        lea t_drive,a0
        bsr print
        move.b #$FF,CIAB+$300
        move.b #$FF,CIAB+$100
        move.b #$7F,CIAB+$100   ; its motor
        move.b #$77,CIAB+$100
        moveq #30,d0
        bsr wait
        move.b CIAA,d0
        bsr hex2
        move.b #$FF,CIAB+$100
        move.b #$F7,CIAB+$100   ; and off again
        move.b #$FF,CIAB+$100

; ---- Paula's channels, one after the other, and then two with the filter off ----
        lea t_sound,a0
        moveq #6,d0
        bsr line
        lea WAVE,a0
        moveq #-64,d0
.up:    move.b d0,(a0)+
        add.b #16,d0
        cmp.b #64,d0
        bne .up
.down:  move.b d0,(a0)+
        sub.b #16,d0
        cmp.b #-64,d0
        bne .down
        lea HW+$A0,a2
        moveq #1,d3
        move.w #428,d2
.channel: move.l #WAVE,(a2)
        move.w #8,4(a2)
        move.w d2,6(a2)
        move.w #64,8(a2)
        move.w d3,d0
        or.w #$8200,d0
        move.w d0,HW+$96
        moveq #12,d0
        bsr wait
        move.w d3,HW+$96
        sub.w #80,d2
        lea 16(a2),a2
        add.w d3,d3
        cmp.w #16,d3
        bne .channel
        move.b #2,CIAA
        move.w #$8203,HW+$96
        moveq #12,d0
        bsr wait
        move.w #$000F,HW+$96
        move.b #0,CIAA
        lea t_done,a0
        bsr print
        move.w #$FF00,HW+$34
        lea t_ready,a0
        moveq #8,d0
        bsr line

; ---- for ever: the last sixteen of the keyboard's codes, and the two ports ----
        move.b #0,CIAA+$E00
keys:   lea t_keys,a0
        moveq #10,d0
        bsr line
        lea LATEST,a0
        moveq #15,d1
.show:  move.b (a0)+,d0
        bsr hex2
        bsr space
        dbra d1,.show
        lea t_ports,a0
        moveq #11,d0
        bsr line
        move.w HW+$0A,d0
        bsr hex4
        bsr space
        move.w HW+$0C,d0
        bsr hex4
        bsr space
        move.b CIAA,d0
        and.b #$C0,d0
        bsr hex2
        bsr space
        move.w HW+$16,d0
        and.w #$5500,d0
        bsr hex4
.wait:  btst #3,CIAA+$D00       ; eight bits have come
        beq keys
        lea LATEST,a0
        moveq #14,d1
.move:  move.b 1(a0),(a0)+
        dbra d1,.move
        move.b CIAA+$C00,d0
        not.b d0
        ror.b #1,d0
        move.b d0,(a0)
        move.b #$40,CIAA+$E00   ; the line low for a while, which says so
        moveq #1,d0
        bsr wait
        move.b #0,CIAA+$E00
        bra .wait

; ---- the expansion boards: each is given an address, and its memory tested ----
boards: lea t_boards,a0
        moveq #3,d0
        bsr line
        move.l #.end,RESUME
        move.l sp,SAVED
        lea $7F00000,a0         ; first the A3000's and the A4000's own
        move.l #$1234ABCD,(a0)
        cmp.l #$1234ABCD,(a0)
        bne .next
        lea t_board,a0
        bsr print
        lea $7F00000,a0
        lea $8000000,a1
        move.l #1028,d4
        lea .own,a6
        bra ramtest
.own:   bsr verdict
        bsr space
.next:  move.w BOARD,d0
        move.w BOARD+2,d1
        and.w #$F000,d0
        lsr.w #8,d0
        and.w #$F000,d1
        lsr.w #8,d1
        lsr.w #4,d1
        or.w d1,d0
        cmp.b #$FF,d0
        beq .last
        move.b d0,d2
        and.b #$C0,d2
        cmp.b #$C0,d2
        beq .two
        cmp.b #$80,d2
        bne .end
        bsr hex2                ; a Zorro III one: at $10000000, a megabyte of it
        bsr space
        move.w #$1000,BOARD+$44
        lea $10000000,a0
        lea $10100000,a1
        bra .test
.two:   bsr hex2
        bsr space
        btst #5,d0
        beq .other
        and.w #7,d0
        subq.w #1,d0
        bmi .most
        moveq #1,d1             ; 64K and up
        lsl.l d0,d1
        swap d1
        bra .there
.most:  move.l #$800000,d1
.there: move.w #$0000,BOARD+$4A
        move.w #$2000,BOARD+$48
        lea FAST,a0
        movea.l d1,a1
        adda.l #FAST,a1
.test:  move.l #1028,d4
        lea .tested,a6
        bra ramtest
.tested: bsr verdict
        bsr space
        bra .last
.other: move.w #$9000,BOARD+$4A ; not memory: out of the way
        move.w #$E000,BOARD+$48
        bra .next
.last:
.end:   lea t_end,a0
        bra print

; ---- parts ----
blitted: btst #6,HW+$02
        btst #6,HW+$02
        bne blitted
        rts
timer:  move.b CIAA+$700,d0
        lsl.w #8,d0
        move.b CIAA+$600,d0
        rts
count:  moveq #1,d0
        bsr wait
        move.w FRAMES,d1
        moveq #0,d0
.count: addq.l #1,d0
        cmp.w FRAMES,d1
        beq .count
        bra hex4
wait:   move.w FRAMES,d1        ; D0 frames
.same:  cmp.w FRAMES,d1
        beq .same
        subq.w #1,d0
        bne wait
        rts

trouble: movea.l SAVED,sp
        move.l RESUME,-(sp)
        rts
; A new frame: where each plane and sprite begins
frame:  movem.l d0-d1/a0,-(sp)
        move.w #$0070,HW+$9C
        addq.w #1,FRAMES
        lea HW+$E0,a0
        move.l PLANES,d0
        moveq #7,d1
.plane: move.l d0,(a0)+
        add.l STEP,d0
        dbra d1,.plane
        tst.w SPOTS
        beq .end
        lea HW+$120,a0
        move.l #SPRITE,d0
        moveq #7,d1
.sprite: move.l d0,(a0)+
        add.l #72,d0
        dbra d1,.sprite
.end:   movem.l (sp)+,d0-d1/a0
ignored: rte

; the letter D0 at column D1 of row D2
show:   sub.w #' ',d0
        lsl.w #3,d0
        lea font,a0
        adda.w d0,a0
        lea SCREEN,a1
        mulu #640,d2
        adda.l d2,a1
        adda.w d1,a1
        moveq #7,d3
.row:   move.b (a0)+,(a1)
        lea 80(a1),a1
        dbra d3,.row
        rts

        include "../common/ram68000.asm"
        include "../common/text68000.asm"
modes:  dwbe $5200,$6200,$6A00,$6600,0
colours: dwbe $000,$F00,$0F0,$FF0,$00F,$F0F,$0FF,$FFF,$555,$A55,$5A5,$AA5,$55A,$A5A,$5AA,$AAA
t_title: db "VITRINE TESTS THE AMIGA",0
t_chip: db "CHIP RAM TO ",0
t_slow: db "  SLOW RAM TO ",0
t_boards: db "BOARDS ",0
t_board: db "MOTHERBOARD ",0
t_end:  db "END",0
t_loops: db "LOOPS A FRAME ",0
t_caches: db "  WITH CACHES ",0
t_none: db "NONE",0
t_agnus: db "  AGNUS ",0
t_denise: db "  DENISE ",0
t_blitter: db "BLITTER ",0
t_cia:  db "  CIA ",0
t_clock: db "  CLOCK ",0
t_drive: db "  DRIVE ",0
t_sound: db "SOUND ",0
t_done: db "DONE",0
t_ready: db "READY",0
t_keys: db "KEYS ",0
t_ports: db "PORTS ",0
        align 2
font:   font 8
