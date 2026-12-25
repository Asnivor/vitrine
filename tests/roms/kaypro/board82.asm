; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Kaypro II and 4, whose picture is in the memory: 2K (and 2K of nothing) in the place of the
; start-up ROM, and behind it the letters for the character ROM. What it does is in common.asm.
        cpu z80
YEAR    equ '2'
PRINT   equ $08                 ; a Z80 PIO's port A, and its commands
SYSTEM  equ $1C                 ; another's: drives, side, the printer's strobe, density, motors, and the ROM in
READY   equ $C0
ROMOUT  equ $40
DRIVE   equ $81
SCREEN  equ $3000
WIDTH   equ 128
WRAP    equ 72
CELLS   equ $1000
        include "common.asm"
        include "../common/z80_cells.asm"

board:  ld a,READY
        out (SYSTEM),a
        ld a,$CF                ; port A gives, but for bit 3
        out (SYSTEM+1),a
        ld a,$08
        out (SYSTEM+1),a
        ld a,$0F
        out (PRINT+1),a
        ret
picture:
        ld hl,SCREEN
        ld de,$1000
        exx
        ld hl,SCREEN
        ld de,$1000
        ld ix,.tested
        jp ramtest
.tested:
        push af
        call clear
        pop af
        ret
printer:
        out (PRINT),a
        ld a,READY+$10
        out (SYSTEM),a
        ld a,READY
        out (SYSTEM),a
        ret
extras: ld hl,t_printer
        call print
        in a,(SYSTEM)
        and $08
        call hex
        ld a,10
        call putc
        ld hl,t_flash
.flash: ld a,(hl)
        inc hl
        or a
        ret z
        or $80
        call putc
        jr .flash
t_printer: db 10,"PRINTER ",0
t_flash: db "FLASHING",0
        ds $1000-$,$FF

; ---- the character ROM: five dots by eight lines, a 0 for a dot. Only the second half counts ----
        ds $500,$FF
        font 8, narrow, inverse
        ds $100,$FF
