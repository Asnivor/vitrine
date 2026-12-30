; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Orion-Pro: 8K in the place of its first BIOS ROM, which stays at 0.
        cpu z80
RAM_FIRST equ $20
SEGMENTS equ 4                  ; ports: which 16K are in each of the first three quarters
ROM2_PAGE equ 9
SWITCHES equ 10
AS_ORION equ $90                ; the Orion-128's devices at the top, and this ROM
        org 0
        di
        ld a,AS_ORION
        out (SWITCHES),a
        include "text.asm"

title:  db "VITRINE TEST ROM - ORION-PRO",0

extra:  call say
        db 0,6,"SEGMENTS ",0
        ld a,$A5
        ld ($8000),a
        ld a,2                  ; the third 16K in the second quarter
        out (SEGMENTS+1),a
        ld a,AS_ORION+2
        out (SWITCHES),a
        ld a,($4000)
        cp $A5
        ld a,AS_ORION
        out (SWITCHES),a
        call verdict
        call say
        db 0,7,"SECOND ROM, FOUR PAGES ",0
        ld a,AS_ORION+8
        out (SWITCHES),a
        ld e,0
        ld d,0
.page:  ld a,e
        out (ROM2_PAGE),a
        ld a,($2000)
        xor e
        or d
        ld d,a
        inc e
        ld a,e
        cp 4
        jp nz,.page
        ld a,AS_ORION
        out (SWITCHES),a
        ld a,d
        or a
        call verdict
        ld a,$94                ; the pictures of three planes and of four, with and without the 64 columns
        ld (MODE),a
        ld a,8
        call pause
        ld a,$10
        ld (MODE),a
        ld a,8
        jp pause
