; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own ROM for the Super A'Can's 68000, in the place of UMC's. It tries the RAM of the cartridge's UM6650, looks
; at the first two letters of its ROM and at the mark at 2000h, and then goes: from the RAM, as this ROM isn't there any
; more once the switch is thrown. A cartridge that it doesn't take leaves the picture red.
        cpu 68000
LOCK    equ $EB0D01             ; the data; the address is two further
SWITCH  equ $E9001C
STACK   equ $FFFF00
STUB    equ $FFE000

        org 0
        dwbe STACK>>16,STACK&$FFFF
        dwbe 0,start

        org $40
start:  move.w #$2700,sr
        lea LOCK,a0
        moveq #$40,d0           ; the RAM: each has its own address
.fill:  move.b d0,2(a0)
        move.b d0,(a0)
        addq.b #1,d0
        cmp.b #$60,d0
        bne .fill
        moveq #$40,d0
.check: move.b d0,2(a0)
        cmp.b (a0),d0
        bne wrong
        addq.b #1,d0
        cmp.b #$60,d0
        bne .check
        move.b #$20,2(a0)
        cmp.b #'U',(a0)
        bne wrong
        move.b #$21,2(a0)
        cmp.b #'M',(a0)
        bne wrong
        cmp.l #$A5BBB36E,$2000
        bne wrong
        lea stub,a0
        lea STUB,a1
        moveq #15,d0
.copy:  move.w (a0)+,(a1)+
        dbra d0,.copy
        jmp STUB
stub:   move.w #$000A,SWITCH
        move.l 0,sp
        move.l 4,a0
        jmp (a0)
wrong:  move.w #$001F,$F00200
.stop:  bra .stop
