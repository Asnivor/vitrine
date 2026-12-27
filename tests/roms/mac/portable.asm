; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our own ROM for the Macintosh Portable and the PowerBook 100: 8K, over and over. later_mac.asm has what it does, and
; pmu.asm lets it go.
        cpu 68000
ROM     equ $900000
BASE    equ 0
VIA     equ $F70000
SCCR    equ $FD0000
SCCW    equ SCCR
SCSI    equ $F90000
SOUND   equ $FB0000
IWM     equ $F60001
VIDEO   equ $FA0000
CACHES  equ 0
KEYS    equ 0                   ; they'd need the power manager's own program
        include "later_mac.asm"

board:  move.b #$21,VIA         ; no request of the power manager
        move.b #$21,VIA+$400
        move.b #0,VIA+$600
        movea.l a6,a5
        bra count_ram

; The picture's 32K, a bit to a dot
picture: lea VIDEO,a0
        lea VIDEO+$8000,a1
        lea .tested,a6
        bra ramtest
.tested: lea VIDEO,a0
        move.w #80,d0
        move.w #400,d6
        bsr bars
        moveq #10,d0
        bsr pause
        move.l #VIDEO,SCREEN
        move.w #80,ROW
        move.w #400,d6
        rts

ticks:  rts                     ; the board makes them

; The power manager gives each byte back turned round
own:    lea .title,a0
        bsr row
        move.b #$5A,d1
        bsr .ask
        move.b #$C3,d1
        bsr .ask
        bsr verdict
        bra scsi
.ask:   move.b d1,VIA+$1E00
        move.b #$FF,VIA+$600
        move.b #$20,VIA         ; a request
.answer: btst #1,VIA
        bne .answer
        move.b #0,VIA+$600
        nop
        move.b VIA+$1E00,d0
        move.b #$21,VIA
.free:  btst #1,VIA
        beq .free
        not.b d0
        cmp.b d0,d1
        beq .right
        addq.w #1,d7
.right: rts
.title: db "POWER MANAGER ",0
t_title: db "VITRINE TESTS THE MACINTOSH PORTABLE",0
        align 2
