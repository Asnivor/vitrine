; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our own ROM for the Macintosh Quadra 700: 8K, over and over. later_mac.asm has what it does.
        cpu 68000
ROM     equ $40000000
BASE    equ $80000
VIA     equ $50000000
VIA2    equ $50002000
SCCR    equ $5000C000
SCCW    equ SCCR
SCSI    equ $5000F000
SOUND   equ $50014000
IWM     equ $5001E000
BANKS   equ $5000E000           ; the memory controller
DAFB    equ $F9800000
VIDEO   equ $F9000000
CACHES  equ 2                   ; a 68040's
KEYS    equ 1
        include "later_mac.asm"

; 4 MB on the board, and the SIMMs at 64 MB, to see how much they are, and then after the first
board:  move.b #$20,VIA+$600
        move.b #$F7,VIA+$400
        move.b #$F7,VIA
        move.l #%111111111111010000,d1
        lea .apart,a5
        bra banks
.apart: move.l #$12345678,d0
        lea $4000000,a2
        move.l d0,(a2)
        move.l #$400000,d1
.more:  lea $4000000,a1
        adda.l d1,a1
        cmpa.l #$8000000,a1
        beq .size
        clr.l (a1)
        cmp.l (a2),d0
        bne .size
        lsl.l #1,d1
        bra .more
.size:  movea.l d1,a3
        adda.l #$400000,a3
        move.l #%111111111111000001,d1
        movea.l a6,a5
banks:  lea BANKS+3,a0          ; the starts of three banks, six bits each, and then they count
        moveq #17,d0
.bit:   move.b d1,(a0)
        addq.l #4,a0
        lsr.l #1,d1
        dbra d0,.bit
        move.b #0,BANKS+$A0
        jmp (a5)

; The DAFB's picture memory, and each depth of colour
picture: lea VIDEO,a0
        lea VIDEO+$200000,a1
        lea .tested,a6
        bra ramtest
.tested: move.l #0,DAFB
        move.l #0,DAFB+4
        move.l #256,DAFB+8      ; 1024 bytes to a line
        move.l #0,DAFB+$200
        moveq #0,d3
.colour: move.w d3,d0
        bsr colour
        moveq #2,d0
.part:  swap d1
        moveq #0,d2
        move.b d1,d2
        move.l d2,DAFB+$210
        swap d1
        lsl.l #8,d1
        dbra d0,.part
        addq.w #1,d3
        cmp.w #256,d3
        bne .colour
        move.l #0,DAFB+$100     ; on
        moveq #0,d5
.depth: moveq #0,d0             ; 1, 2, 4, 8 and 32 bits
        lea .depths,a0
        adda.w d5,a0
        move.b (a0),d0
        move.l d0,DAFB+$220
        lea VIDEO,a0
        move.w #1024,d0
        move.w #480,d6
        bsr bars
        moveq #30,d0
        bsr pause
        addq.w #1,d5
        cmp.w #5,d5
        bne .depth
        move.l #0,DAFB+$220
        move.l #0,DAFB+$200
        moveq #2,d0
.white: move.l #$FF,DAFB+$210
        dbra d0,.white
        moveq #2,d0
.black: move.l #0,DAFB+$210
        dbra d0,.black
        move.l #VIDEO,SCREEN
        move.w #1024,ROW
        move.w #480,d6
        rts
.depths: db 0,8,16,24,28
        align 2

ticks:  move.b #$80,VIA2+$400   ; sixty a second, from VIA2's first timer
        move.b #$C0,VIA2+$1600
        move.b #lo(6510),VIA2+$800
        move.b #hi(6510),VIA2+$A00
        rts

; The clock, the 53C96's configuration and the Ethernet chip's registers
own:    bsr mathematics
        bsr clock
        lea .title,a0
        bsr row
        move.b #$17,SCSI+$80
        move.b #$48,SCSI+$C0
        cmp.b #$17,SCSI+$80
        beq .first
        addq.w #1,d7
.first: cmp.b #$48,SCSI+$C0
        beq .second
        addq.w #1,d7
.second: bsr verdict
        lea .ether,a0
        bsr row
        move.w #$1234,$5000A00A
        cmp.w #$1234,$5000A00A
        beq .third
        addq.w #1,d7
.third: bra verdict
.title: db "SCSI ",0
.ether: db "ETHERNET ",0
t_title: db "VITRINE TESTS THE QUADRA 700",0
        align 2
