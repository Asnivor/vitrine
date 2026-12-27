; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for a Commodore 1571: see drive_cbm.asm.
VARS    equ $00
RAM_SKIP equ 0
RAM_END equ 8
BUS     equ $1800               ; the first 6522: bit 1 pulls DATA down and bit 3 CLK
MOTOR   equ $1C00
DISK    equ $2000               ; the WD1770
CIA     equ $4000
IDLE    equ 0
ONE     equ 2
CLK     equ 8
WAIT    equ 12
        include "drive_cbm.asm"

        org $FE40
t_chips: db " CHIPS ",0
chips:  lda #0
        sta BUS
        sta BUS+1               ; 1 MHz, the lower head
        lda #$1A
        sta BUS+2
        lda #$27
        sta BUS+3
        lda #8                  ; the lamp on
        sta MOTOR
        lda #$6F
        sta MOTOR+2
        lda #$5A                ; a latch in each 6522, the 6526's port and the disk chip's track
        sta BUS+6
        sta MOTOR+6
        sta DISK+1
        ldx #$FF
        stx CIA+3
        sta CIA+1
        ldx #20
.wait:  dex
        bne .wait
        eor BUS+6
        sta CHIPS
        lda MOTOR+6
        eor #$5A
        ora CHIPS
        sta CHIPS
        lda DISK+1
        eor #$5A
        ora CHIPS
        sta CHIPS
        lda CIA+1
        eor #$5A
        ora CHIPS
        ldx #0
        stx CIA+3
        rts
