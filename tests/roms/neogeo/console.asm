; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; What stands in for the Neo Geo's own ROM in the tests: it tests the RAM without a stack, puts a cartridge's vectors in
; place of its own and goes to the cartridge, with the result in D7. Without a cartridge it shows a colour.
        cpu 68000
STACK   equ $10F300
SYSTEM  equ $C00000

        org SYSTEM
        dwbe STACK>>16,STACK&$FFFF
        dwbe start>>16,start&$FFFF
        ds $78
start:  move.w #$2700,sr
        move.w #7,$3C000C               ; no interrupt waits
        moveq #0,d7
        lea $100000,a0
.fill:  move.w a0,(a0)+
        cmpa.l #$110000,a0
        bne .fill
        lea $100000,a0
.check: move.w (a0),d0
        cmp.w a0,d0
        beq .same
        moveq #1,d7
.same:  addq.l #2,a0
        cmpa.l #$110000,a0
        bne .check
        move.b #1,$3A001F               ; the first colours
        cmp.l #$4E454F2D,$100           ; NEO-
        bne .alone
        move.b #1,$3A0013               ; the cartridge's vectors
        jmp $122
.alone: move.w #$20A5,$401FFE
.stay:  bra .stay
