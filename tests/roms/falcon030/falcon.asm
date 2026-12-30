; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our own ROM for the Atari Falcon030, 512K at $E00000: these 8K, over and over. It tests the memory, sets the Videl for the
; monitor that is plugged in and shows 16 and 256 colours and true colour, and tries the processor's caches, the 68882, the
; timers, the blitter, the DSP56001 with a program of nine words, the clock and its bytes, the disk controller, the
; keyboard's processor, the sound and the pads. The words are in ASCII from $1000 on, 80 to a row.
        cpu 68000
FITTED  equ $FFFF8006           ; the monitor in the top bits, and then the memory
VIDEL   equ $FFFF8200
COLOURS equ $FFFF9800
DSP     equ $FFFFA200
VARS    equ $800
STRIDE  equ VARS+48
TWICE   equ VARS+50
WORDS   equ $1000
COLUMNS equ 80
BUFFER  equ $2000
STACK   equ $8000
SCREEN  equ $10000

        org $E00000
rom:    bra start               ; (what is taken for the stack)
        dwbe start>>16,start&$FFFF
start:  move.w #$2700,sr
        moveq #0,d7
        movea.l #$100000,a1
        move.b FITTED,d0
        and.b #$30,d0
        beq .sized
        movea.l #$400000,a1
        cmp.b #$10,d0
        beq .sized
        movea.l #$E00000,a1
.sized: lea 8,a0
        move.l #1028,d4
        lea .tested,a6
        bra ramtest
.tested: lea STACK,sp
        lea VARS,a0
.clear: clr.l (a0)+
        cmpa.l #WORDS,a0
        bne .clear
.blank: move.l #$20202020,(a0)+
        cmpa.l #WORDS+25*COLUMNS,a0
        bne .blank
        movem.l d7/a1,-(sp)
        bsr start_interrupts

; ---- the picture: what each monitor needs, and then the modes that it can show ----
        lea COLOURS,a0
        moveq #0,d1
.colour: move.w d1,d0
        mulu #$0B5,d0
        move.b d0,(a0)
        lsl.b #4,d0
        move.b d0,3(a0)
        lsr.w #4,d0
        move.b d0,1(a0)
        clr.b 2(a0)
        addq.l #4,a0
        addq.w #1,d1
        cmp.w #256,d1
        bne .colour
        move.l #0,COLOURS
        move.l #$FFFF00FF,COLOURS+60
        move.b FITTED,d0
        lsr.b #6,d0
        and.w #3,d0
        lea vga,a3
        move.b #1,TWICE
        cmp.w #2,d0
        beq .chosen
        lea rgb,a3
        clr.b TWICE
        cmp.w #0,d0
        bne .chosen
        lea mono,a3
        move.b #1,MONO
        move.w #80,STRIDE
        clr.b TWICE
.chosen: move.b #SCREEN>>16,VIDEO+1
        move.b #hi(SCREEN),VIDEO+3
.set:   move.w (a3)+,d0         ; the shape of the line and of the field
        bmi .shaped
        lea VIDEL,a0
        adda.w d0,a0
        move.w (a3)+,(a0)
        bra .set
.shaped: tst.b MONO
        beq .modes
        move.w #0,PALETTE
        lea SCREEN,a0
        lea SCREEN+32000,a1
        bsr clear
        bra .words
.modes: move.w #640,STRIDE      ; 256 colours
        bsr set_mode
        lea SCREEN,a0
        lea SCREEN+128000,a1
        bsr bars256
        moveq #40,d0
        bsr wait
        bsr set_mode            ; true colour
        lea SCREEN,a0
        moveq #0,d0
.true:  move.w d0,(a0)+
        add.w #$0103,d0
        cmpa.l #SCREEN+256000,a0
        bne .true
        moveq #40,d0
        bsr wait
        move.w #320,STRIDE      ; and the ST's own shifter, with the STE's colours
        bsr set_mode
        lea SCREEN,a0
        lea SCREEN+153600,a1
        bsr clear
        lea SCREEN+184*320,a0
        lea SCREEN+200*320,a1
        tst.b TWICE
        beq .bars
        lea SCREEN+400*320,a0
        lea SCREEN+480*320,a1
.bars:  bsr bars16

.words: lea t_title,a0
        moveq #0,d0
        bsr line
        movem.l (sp)+,d7/a1
        lea t_ram,a0
        moveq #2,d0
        bsr line
        move.l a1,d0
        bsr hex8
        bsr space
        bsr verdict
        lea t_monitor,a0
        bsr print
        move.b FITTED,d0
        bsr hex2
        moveq #3,d0
        bsr timing
        moveq #4,d0
        bsr caches
        moveq #5,d0
        bsr blitter
        moveq #6,d0
        bsr signals
        moveq #7,d0
        bsr disk
        moveq #8,d0
        bsr clock
        moveq #9,d0
        bsr keyboard
        moveq #10,d0
        bsr notes
        moveq #11,d0
        bsr samples
        lea t_ready,a0
        moveq #12,d0
        bsr line
        bra keys

set_mode: move.w (a3)+,VIDEL+$8A ; where the display ends, the words of a line, the planes and the dots
        move.w (a3)+,VIDEL+$10
        move.w (a3)+,VIDEL+$66
        move.w (a3)+,VIDEL+$C2
        rts

; The DSP's program squares what it is sent and returns both halves.
signals: lea .title,a0
        bsr line
        move.b #14,PSG
        move.b #$37,PSG+2       ; its reset
        moveq #100,d0
.reset: dbra d0,.reset
        move.b #$27,PSG+2
        moveq #100,d0
.start: dbra d0,.start
        lea .program,a1
        moveq #.words-1,d3
.load:  bsr .send
        dbra d3,.load
        move.b #8,DSP           ; it's all there
        bsr .send
        lea .answers,a1
        bsr .receive
        bsr .receive
        bra verdict
.send:  btst #1,DSP+2
        beq .send
        move.b (a1)+,DSP+5
        move.b (a1)+,DSP+6
        move.b (a1)+,DSP+7
        rts
.receive: move.w #$7FFF,d1
.look:  btst #0,DSP+2
        dbne d1,.look
        move.b (a1)+,d0
        cmp.b DSP+5,d0
        bne .wrong
        move.b (a1)+,d0
        cmp.b DSP+6,d0
        bne .wrong
        move.b (a1)+,d0
        cmp.b DSP+7,d0
        bne .wrong
        rts
.wrong: addq.w #1,d7
        rts
.program: db $0A,$A9,$80, 0,0,0 ; jclr #0,x:<<$ffe9,0    a word from the host?
        db $08,$44,$2B          ; movep x:<<$ffeb,x0
        db $20,$00,$80          ; mpy x0,x0,a
        db $08,$CC,$2B          ; movep a1,x:<<$ffeb
        db $0A,$A9,$81, 0,0,5   ; jclr #1,x:<<$ffe9,5    has it been taken?
        db $08,$C8,$2B          ; movep a0,x:<<$ffeb
        db $0C,$00,$00          ; jmp 0
.words  equ 9
        db $12,$34,$56          ; (which is sent)
.answers: db $02,$96,$CD, $96,$19,$C8
.title: db "DSP ",0
        align 2

; The STE's two ports
more_keys: lea .rows,a0
.row:   move.w (a0)+,d1
        beq .end
        move.w d1,$FFFF9202
        move.w $FFFF9200,d0
        bsr hex4
        move.w $FFFF9202,d0
        bsr hex4
        bsr space
        bra .row
.end:   rts
.rows:  dwbe $FFEE,$FFDD,$FFBB,$FF77,0

; 640 by 480: lines of 800 dots of 25.175 MHz, 525 of them. A register and its value each: the line's half, the border's
; and the display's edges and the sync pulse, then the same in half-lines, and the clock.
vga:    dwbe $82,198, $84,144, $86,24, $88,$2A8, $8C,152
        dwbe $A2,1049, $A4,1023, $A6,63, $A8,63, $AA,1023, $AC,1045, $C0,$0186, $FFFF
        dwbe 126,160,$0010,$0005
        dwbe 144,320,$0100,$0005
        dwbe 127,160,$0000,$0008
; 640 by 200 for an RGB monitor or a television: lines of 2048 clocks of 32 MHz, 312 and a half of them
rgb:    dwbe $82,510, $84,408, $86,85, $88,$2A0, $8C,437
        dwbe $A2,624, $A4,613, $A6,47, $A8,131, $AA,531, $AC,619, $C0,$0181, $FFFF
        dwbe 293,320,$0010,$0004
        dwbe 311,640,$0100,$0004
        dwbe 277,160,$0000,$0004
; 640 by 400 for the SM124
mono:   dwbe $82,222, $84,156, $86,50, $88,$20, $8A,86, $8C,176
        dwbe $A2,1001, $A4,880, $A6,70, $A8,75, $AA,875, $AC,996, $C0,$0080
        dwbe $10,40, $66,$0400, $C2,0, $FFFF

        include "../common/atari68000.asm"
        include "../common/atari68030.asm"
        include "../common/ram68000.asm"
        include "../common/text68000.asm"
t_title: db "VITRINE TESTS THE ATARI FALCON030",0
t_ram:  db "RAM TO ",0
t_monitor: db "  MONITOR ",0
t_ready: db "READY",0
