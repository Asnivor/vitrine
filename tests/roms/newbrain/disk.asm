; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The disk controller's own Z80 in the NewBrain's test ROM: 8K of ROM and no RAM. Above that it works in the computer's
; memory. It says there what the call looks like from here, and what the uPD765 and the first drive answer.
        cpu z80
FDC     equ $00
FDCDATA equ $01
LATCH   equ $20
CALL    equ $40
SAID    equ $7E00
WHERE   equ $7D00
STACK   equ $7D80
        org $0000
        ld sp,STACK
        ld hl,SAID+1
        ld (WHERE),hl
        ld a,$02                ; the chip's reset, then the motors
        out (LATCH),a
        ld a,$01
        out (LATCH),a
        in a,(CALL)
        call hex
        ld a,' '
        call put
        ld a,3                  ; how the drives step
        call fdc_tell
        ld a,$AF
        call fdc_tell
        ld a,3
        call fdc_tell
        call fdc_test
        xor a
        out (LATCH),a
        call put
        ld a,' '
        ld (SAID),a
        halt

hex:    push af
        rrca
        rrca
        rrca
        rrca
        call .digit
        pop af
.digit: and 15
        add a,'0'
        cp '9'+1
        jr c,put
        add a,'A'-'9'-1
put:    push hl
        ld hl,(WHERE)
        ld (hl),a
        inc hl
        ld (WHERE),hl
        pop hl
        ret
        include ../common/z80_upd765.asm
