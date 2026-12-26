; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; A test ROM for the North Star Horizon, in place of its disk controller's PROM (E800-E8FF), which is all the firmware
; the machine has. It tries a byte of RAM, turns the drives' motors on and steps the first drive's head out and in,
; reading the controller's status, says what it found on the terminal and then sends back what is typed.
;
;   python tools/testrom/asm.py horizon.asm horizon.bin --size 256

        cpu z80

ORDERS  equ $EA00               ; read with the order in the address's low byte
COMMAND equ $EB00               ; and with the command and the status wanted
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
        ld a,(COMMAND+$15)      ; the motors on
        ld a,(ORDERS+$01)       ; a step out: the head stays at track 0
        ld a,(ORDERS+$11)
        ld a,(ORDERS+$01)
        ld a,(COMMAND+$20)
        and $11                 ; the motors' bit and track 0's
        cp $11
        jr nz,bad
        ld a,(ORDERS+$21)       ; a step in
        ld a,(ORDERS+$31)
        ld a,(ORDERS+$21)
        ld a,(COMMAND+$20)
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

t_name: db "HORIZON ",0
t_good: db "GOOD",13,10,0
t_fail: db "FAIL",13,10,0

        ds $E900-$,$FF
