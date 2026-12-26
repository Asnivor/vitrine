; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; A test ROM for the North Star Horizon with the single density controller (MDS-A), in place of that controller's
; PROM, as horizon.asm is for the double density one: the registers are laid out differently. It tries a byte of RAM, turns the drives' motors on and steps the first drive's head out and in,
; reading the controller's status, says what it found on the terminal and then sends back what is typed.
;
;   python tools/testrom/asm.py horizon_single.asm horizon_single.bin --size 256

        cpu z80

COMMAND equ $EB00               ; read with the command in the address's low byte: bit 7 keeps the motors on
SERIAL  equ 2                   ; the left serial port's data; its status is the next port
STACK   equ $0100

        org $E800
start:  ld sp,STACK
        ld hl,t_name
        call print
        ld hl,$4000             ; a byte of RAM, both ways
        ld (hl),$5A
        ld a,(hl)
        cp $5A
        jr nz,bad
        cpl
        ld (hl),a
        cp (hl)
        jr nz,bad
        ld a,(COMMAND+$9C)      ; the motors on, and the steps go outwards
        ld a,(COMMAND+$89)      ; a step: the head stays at track 0
        ld a,(COMMAND+$88)
        ld a,(COMMAND+$90)
        and $11                 ; the motors' bit and track 0's
        cp $11
        jr nz,bad
        ld a,(COMMAND+$9D)      ; inwards
        ld a,(COMMAND+$89)
        ld a,(COMMAND+$88)
        ld a,(COMMAND+$90)
        and $01
        jr nz,bad
        ld hl,t_good
        jr say
bad:    ld hl,t_fail
say:    call print
echo:   in a,(SERIAL+1)
        and 2
        jr z,echo
        in a,(SERIAL)
        call put
        jr echo

print:  ld a,(hl)
        or a
        ret z
        call put
        inc hl
        jr print

put:    push af
.wait:  in a,(SERIAL+1)
        and 1
        jr z,.wait
        pop af
        out (SERIAL),a
        ret

t_name: db "SINGLE ",0
t_good: db "GOOD",13,10,0
t_fail: db "FAIL",13,10,0

        ds $E900-$,$FF
