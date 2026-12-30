; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our own ROM for the TF-20 disk unit's processor, 2K. It copies itself into the memory at F800, turns the ROM off, reads
; the first side of the disk's first track with a halt for each byte, and then answers what comes on the serial line:
; the first byte with the sum of what it read (8 bits), and each one after with its complement.
        cpu z80
SERIAL  equ $F0                 ; channel A's data, and its control at F1
ROMOFF  equ $F6
MOTOR   equ $F8                 ; a write turns the motors, a read ends a transfer
STATUS  equ $FA
DATA    equ $FB
HIGH    equ $F800

        org $0000
        ld sp,HIGH
        ld hl,program
        ld de,HIGH
        ld bc,program_end-program
        ldir
        jp HIGH

program:
        phase HIGH
        in a,(ROMOFF)
        ld a,1
        out (MOTOR),a
        ld hl,0                 ; about a second
.wait:  dec hl
        ex (sp),hl
        ex (sp),hl
        ld a,h
        or l
        jr nz,.wait
        ld hl,t_start
        ld b,5
        call command
        call finished
        ld hl,t_read
        ld b,9
        call command
        ld hl,$4000
        ld de,16*256
.byte:  ei
        halt
        in a,(STATUS)
        and $20
        jr z,.over              ; it stopped by itself
        in a,(DATA)
        ld (hl),a
        inc hl
        dec de
        ld a,d
        or e
        jr nz,.byte
        in a,(MOTOR)
        ei
        halt
.over:  di
        ld b,7
.result: call answer
        djnz .result
        ld c,0
        ld hl,$4000
        ld de,16*256
.sum:   ld a,(hl)
        add a,c
        rlca                    ; so that the order counts
        ld c,a
        inc hl
        dec de
        ld a,d
        or e
        jr nz,.sum
        ld hl,t_serial
        ld b,9
.set:   ld a,(hl)
        inc hl
        out (SERIAL+1),a
        djnz .set
        call hear
        ld a,c
.reply: call say
        call hear
        cpl
        jr .reply

hear:   in a,(SERIAL+1)
        rrca
        jr nc,hear
        in a,(SERIAL)
        ret
say:    push af
.full:  in a,(SERIAL+1)
        and 4
        jr z,.full
        pop af
        out (SERIAL),a
        ret

; B bytes at HL to the controller
command: in a,(STATUS)
        and $C0
        cp $80
        jr nz,command
        ld a,(hl)
        inc hl
        out (DATA),a
        djnz command
        ret
answer: in a,(STATUS)
        and $C0
        cp $C0
        jr nz,answer
        in a,(DATA)
        ret
; until the head is there: a drive that gets ready interrupts too
finished: ei
        halt
        di
        ld hl,t_sense
        ld b,1
        call command
        call answer
        ld c,a
        call answer
        bit 5,c
        jr z,finished
        ret

t_start: db $03,$8F,$1B,$07,$00 ; the drives' times, without DMA; the first drive to its first track
t_sense: db $08
t_read: db $46,$00,0,0,1,1,16,$0E,$FF
t_serial: db $18,4,$44,3,$C1,5,$68,1,0 ; 16 clocks to a bit, eight bits, on, and nothing interrupts
        dephase
program_end:
