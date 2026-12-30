; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; For the FD-5 floppy unit's own Z80, in the place of its 16K of ROM. It tests its RAM, and then answers each byte from the
; M5 with one of its own:
;   0  47 if the RAM is good, else 46       1  the byte itself, turned over
;   2  the uPD765's main status             3  the drive's status, with the motor on: is there a disk, is it on track 0
;   4  the drive's status after it was sent to track 0, with whether it asked for its interrupt in the bit 7
;   5  what the interrupt was               6  the track it is on        7  the link's status
        cpu z80
FDC     equ $00
FDCDATA equ $01
LINK    equ $10
TOM5    equ $20
FROMM5  equ $30
MOTOR   equ $40

        org 0
        di
        jp start

        org $0038               ; the uPD765 wants to say something
        push af
        ld a,1
        ld ($8001),a
        pop af
        ret                     ; and will go on wanting it: no more interrupts until it was asked

start:  ld d,$40
        ld c,$C0
        ld ix,.done
        jp ram_test
.done:  ld sp,$FFF0
        ld a,e
        ld ($8000),a
        im 1
        xor a
        ld ($8001),a
        ld hl,commands
.next:  in a,(FROMM5)
        bit 3,a                 ; low while there is a byte for us
        jr nz,.next
        in a,(LINK)
        ld c,a
        push hl
        ld a,(hl)
        inc hl
        ld h,(hl)
        ld l,a
        call jump
        ld c,a
.full:  in a,(FROMM5)
        bit 2,a
        jr nz,.full
        ld a,c
        out (LINK),a
        pop hl
        inc hl
        inc hl
        jr .next
jump:   jp (hl)

commands: dw ram, turned, status, drive, home, reason, track, link

ram:    ld a,($8000)
        add a,$46
        xor 1
        ret
turned: ld a,c
        cpl
        ret
status: in a,(FDC)
        ret
drive:  out (MOTOR),a
        ld hl,0
.wait:  dec hl
        ld a,h
        or l
        jr nz,.wait
drive_status:
        ld a,4
        call tell
        xor a
        call tell
        jp ask
home:   ld a,7
        call tell
        xor a
        call tell
        ei
        ld hl,0
.wait:  ld a,($8001)
        or a
        jr nz,.there
        dec hl
        ld a,h
        or l
        jr nz,.wait
.there: di
        rrca
        and $80
        ld b,a
        ld a,8                  ; what was it?
        call tell
        call ask
        ld ($8002),a
        call ask
        ld ($8003),a
        push bc
        call drive_status
        pop bc
        or b
        ret
reason: ld a,($8002)
        ret
track:  ld a,($8003)
        ret
link:   in a,(FROMM5)
        ret

; A to the uPD765, or a byte from it to A
tell:   push af
.wait:  in a,(FDC)
        and $C0
        cp $80
        jr nz,.wait
        pop af
        out (FDCDATA),a
        ret
ask:    in a,(FDC)
        and $C0
        cp $C0
        jr nz,ask
        in a,(FDCDATA)
        ret

        include "../common/z80_ram_test.asm"
