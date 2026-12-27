; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for a Commodore 1541: see drive_cbm.asm.
VARS    equ $00
RAM_SKIP equ 0
BUS     equ $1800               ; the first 6522: bit 1 pulls DATA down and bit 3 CLK
MOTOR   equ $1C00
IDLE    equ 0
ONE     equ 2
CLK     equ 8
RAM_END equ 8
WAIT    equ 12
        include "drive_cbm.asm"

        org $FE40
t_chips: db " VIA ",0
chips:  lda #0
        sta BUS
        sta MOTOR
        lda #$1A
        sta BUS+2
        lda #$6F                ; the motor, the head and the lamp go out
        sta MOTOR+2
        lda #8                  ; the lamp on
        sta MOTOR
        lda #$5A                ; a latch in each 6522
        sta BUS+6
        eor #$FF
        sta MOTOR+6
        lda BUS+6
        eor #$5A
        sta CHIPS
        lda MOTOR+6
        eor #$A5
        ora CHIPS
        rts
