; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for a Commodore 1551: see drive_cbm.asm. Its bus is the cable's 6523, where the drive's two
; lines of status are DATA and CLK.
VARS    equ $02
RAM_SKIP equ 2
PORT    equ $4000               ; the 6523: ports A to C, and then their directions
BUS     equ PORT+2              ; bits 0 and 1 are the status, and bit 2 is up for device 8
IDLE    equ $FF
ONE     equ 1
CLK     equ 2
RAM_END equ 8
WAIT    equ 24
        include "drive_cbm.asm"

        org $FE40
t_chips: db " TIA ",0
chips:  lda #IDLE
        sta BUS
        lda #$07
        sta BUS+3
        lda #$6F                ; the 6510's own port: the lamp on, the motor off
        sta $00
        lda #$08
        sta $01
        lda #$FF                ; port B, the head's byte, goes out for a moment
        sta PORT+4
        lda #$5A
        sta PORT+1
        eor PORT+1
        sta CHIPS
        lda #0
        sta PORT+4
        lda BUS+3
        eor #$07
        ora CHIPS
        rts
