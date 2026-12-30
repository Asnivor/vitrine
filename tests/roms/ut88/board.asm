; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the UT-88's first module: 1K at 0, six digits and a hexadecimal keypad. The digits show
;   C04 000   the K of RAM is good (E, and the page, where it isn't)
;   A00 000   nothing at 0800, or CA1C00 with a ROM there
;   then the seconds that the interrupt has counted, the last key's code and how many codes have come, two digits each
        cpu z80
DIGITS  equ $9000
KEYPAD  equ $A0
TAPE    equ $A1
RAM_FIRST equ $C0
RAM_END equ $C4
SECONDS equ $C000
KEY     equ $C001
PRESSES equ $C002

        org 0
        jp start
        ds $38-3
        push af                 ; RST 7, every second
        ld a,(SECONDS)
        inc a
        ld (SECONDS),a
        pop af
        ei
        ret
start:  include "../common/ram8080.asm"
        ld sp,$C400
        ld a,c
        or a
        ld a,$C0
        jp z,.shown
        ld a,$E0
.shown: ld (DIGITS+2),a
        ld a,b
        sub $C0
        ld (DIGITS+1),a
        xor a
        ld (DIGITS),a
        call pause
        ld hl,$0800             ; a calculator ROM isn't all FF
        ld a,$A0
        ld b,0
.look:  ld c,a
        ld a,(hl)
        cp $FF
        ld a,c
        jp z,.empty
        ld a,$CA
        ld b,$1C
.empty: inc l
        jp nz,.look
        ld (DIGITS+2),a
        ld a,b
        ld (DIGITS+1),a
        call pause
        ld bc,250               ; a tone from the tape's bit
.tone:  ld a,1
        out (TAPE),a
        call half
        xor a
        out (TAPE),a
        call half
        dec bc
        ld a,b
        or c
        jp nz,.tone
        xor a
        ld (SECONDS),a
        ld (KEY),a
        ld (PRESSES),a
        ld e,a                  ; E = the keypad's last code
        ei
keys:   ld a,(SECONDS)
        ld (DIGITS+2),a
        ld a,(KEY)
        ld (DIGITS+1),a
        ld a,(PRESSES)
        ld (DIGITS),a
        in a,(KEYPAD)
        cp e
        jp z,keys
        ld e,a
        or a
        jp z,keys               ; let go
        ld (KEY),a
        ld a,(PRESSES)
        inc a
        ld (PRESSES),a
        jp keys

pause:  push af
        push bc
        ld bc,$8000
.wait:  dec bc
        ld a,b
        or c
        jp nz,.wait
        pop bc
        pop af
        ret

half:   ld d,40
.wait:  dec d
        jp nz,.wait
        ret
