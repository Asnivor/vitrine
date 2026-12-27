; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our own ROM for the Atari TT030, 512K at $E00000: these 8K, over and over. It finds and tests both memories, shows the
; colour monitor's modes or the high one, and tries the processor's caches, the 68882, the timers, the clock and its bytes,
; the disk controller, the SCSI chip, the keyboard's processor and the sound. The words are in ASCII from $1000 on, 80 to
; a row.
        cpu 68000
CONFIG  equ $FFFF8001
TTMODE  equ $FFFF8262
COLOURS equ $FFFF8400
SCSI    equ $FFFF8781
TTMFP   equ $FFFFFA80
TTRAM   equ $01000000
VARS    equ $800
STRIDE  equ VARS+48
TWICE   equ VARS+50
ENDS    equ VARS+52
WORDS   equ $1000
COLUMNS equ 80
BUFFER  equ $2000
STACK   equ $8000
SCREEN  equ $10000

        org $E00000
rom:    bra start               ; (what is taken for the stack)
        dwbe start>>16,start&$FFFF
start:  move.w #$2700,sr
        move.b #$0A,CONFIG      ; banks of 8 MB, unless their lines are too many
        move.w #$1234,$2000
        move.w #$5678,$3000
        cmp.w #$1234,$2000
        beq .large
        move.b #$05,CONFIG
.large: lea STACK,sp
        move.l #bus_error,8     ; where each ends there is a bus error
        move.w #$2700,LEVEL
        lea $100000,a0
.more:  bsr probe
        tst.w d0
        bne .end
        adda.l #$100000,a0
        cmpa.l #$E00000,a0
        bne .more
.end:   movea.l a0,a3
        lea TTRAM,a0
.fast:  bsr probe
        tst.w d0
        bne .tested
        adda.l #$400000,a0
        bra .fast
.tested: movea.l a0,a5
        moveq #0,d7
        lea 8,a0
        movea.l a3,a1
        move.l #1028,d4
        lea .next,a6
        bra ramtest
.next:  move.w d7,d5
        moveq #0,d7
        lea TTRAM,a0
        cmpa.l a5,a0
        beq .none
        movea.l a5,a1
        move.l #4100,d4
        lea .none,a6
        bra ramtest
.none:  lea VARS,a0
.clear: clr.l (a0)+
        cmpa.l #WORDS,a0
        bne .clear
.blank: move.l #$20202020,(a0)+
        cmpa.l #WORDS+25*COLUMNS,a0
        bne .blank
        movem.l d5/d7/a3/a5,-(sp)
        bsr start_interrupts

        move.b #SCREEN>>16,VIDEO+1
        move.b #hi(SCREEN),VIDEO+3
        lea COLOURS,a0          ; 256 colours: red, green and blue from the number's bits
        moveq #0,d1
.colour: move.w d1,d0
        mulu #$0B5,d0
        and.w #$0FFF,d0
        move.w d0,(a0)+
        addq.w #1,d1
        cmp.w #254,d1
        bne .colour
        move.l #$00000FFF,(a0)
        move.b #1,TWICE
        btst #7,MFP+1
        bne .shows
        move.b #1,MONO
        move.w #160,STRIDE
        move.w #$0600,TTMODE
        lea SCREEN,a0
        lea SCREEN+153600,a1
        bsr clear
        bra .words
.shows: move.w #320,STRIDE
        lea SCREEN,a0
        lea SCREEN+153600,a1
        bsr bars16
        lea .modes,a2
.mode:  move.w (a2)+,TTMODE     ; ST low, medium and high, and four banks of ST low's colours
        moveq #15,d0
        bsr wait
        cmpa.l #.modes+14,a2
        bne .mode
        move.w #$0700,TTMODE
        lea SCREEN,a0
        lea SCREEN+153600,a1
        bsr bars256
        moveq #30,d0
        bsr wait
        lea SCREEN,a0
        lea SCREEN+153600,a1
        bsr clear
        move.w #$0400,TTMODE
        move.w #0,COLOURS
        move.w #$FFF,COLOURS+30
        lea SCREEN+400*320,a0
        lea SCREEN+153600,a1
        bsr bars16

.words: lea t_title,a0
        moveq #0,d0
        bsr line
        movem.l (sp)+,d5/d7/a3/a5
        lea t_ram,a0
        moveq #2,d0
        bsr line
        move.l a3,d0
        bsr hex8
        bsr space
        move.w d7,-(sp)
        move.w d5,d7
        bsr verdict
        lea t_fast,a0
        bsr print
        move.l a5,d0
        bsr hex8
        bsr space
        move.w (sp)+,d7
        bsr verdict
        moveq #3,d0
        bsr timing
        moveq #4,d0
        bsr caches
        moveq #5,d0
        bsr disk
        lea t_scsi,a0           ; the 5380 keeps what it is given
        bsr print
        move.b #$A5,SCSI
        move.b #$01,SCSI+2
        cmp.b #$A5,SCSI
        beq .kept
        addq.w #1,d7
.kept:  move.b #0,SCSI+2
        bsr verdict
        lea t_mfp,a0            ; the second 68901's timer, which only counts
        bsr print
        move.b #200,TTMFP+$1F
        move.b #7,TTMFP+$19
        moveq #2,d0
        bsr wait
        move.b TTMFP+$1F,d1
        cmp.b #200,d1
        bne .counts
        addq.w #1,d7
.counts: bsr verdict
        moveq #6,d0
        bsr clock
        moveq #7,d0
        bsr keyboard
        moveq #8,d0
        bsr notes
        moveq #9,d0
        bsr samples
        lea t_ready,a0
        moveq #11,d0
        bsr line
        bra keys
.modes: dwbe $0000,$0100,$0200,$0001,$0002,$0003,$000F

more_keys: move.w $FFFF9200,d0
        bra hex4

        include "../common/atari68000.asm"
        include "../common/atari68030.asm"
        include "../common/ram68000.asm"
        include "../common/text68000.asm"
t_title: db "VITRINE TESTS THE ATARI TT030",0
t_ram:  db "RAM TO ",0
t_fast: db "  TT RAM TO ",0
t_scsi: db "  SCSI ",0
t_mfp:  db "  SECOND 68901 ",0
t_ready: db "READY",0
