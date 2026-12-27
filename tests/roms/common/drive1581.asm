; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for a Commodore 1581: see drive_cbm.asm.
VARS    equ $00
RAM_SKIP equ 0
RAM_END equ $20
CIA     equ $4000
BUS     equ CIA+1               ; bit 1 pulls DATA down and bit 3 CLK
DISK    equ $6000               ; the WD1772
IDLE    equ 0
ONE     equ 2
CLK     equ 8
WAIT    equ 24
        include "drive_cbm.asm"

        org $FE40
t_chips: db " CHIPS ",0
chips:  lda #0
        sta BUS
        lda #$3A
        sta CIA+3
        lda #$40                ; the lamp on, the motor off
        ora #$04
        sta CIA
        lda #$65
        sta CIA+2
        lda #$5A                ; the 6526's port of the bus, and the disk chip's track
        sta CIA+5
        sta CIA+4
        lda #$10                ; into the timer, which stands still
        sta CIA+14
        lda CIA+4
        eor #$5A
        sta CHIPS
        lda #$5A
        sta DISK+1
        ldx #20
.wait:  dex
        bne .wait
        lda DISK+1
        eor #$5A
        ora CHIPS
        rts
