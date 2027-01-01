; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Kaypro 10 and 2X, whose picture is behind a CRT controller: 4K in the place of the start-up
; ROM, and behind it the letters for the character ROM. What it does is in common.asm; besides, it shows the attributes, the
; second SIO's state, the clock where there is one, and the hard disk controller's.
        cpu z80
YEAR    equ '4'
SIO2    equ $0C                 ; both channels' data, then both's commands
SYSTEM  equ $14                 ; drives and side (low), the printer's strobe, motors, density, and the ROM in
READY   equ $8F
ROMOUT  equ $0F
DRIVE   equ $9E
PRINT   equ $18
CRTC    equ $1C                 ; which register, the register, and at CRTC+3 the memory at registers 18 and 19
CLOCKAT equ $20                 ; a Z80 PIO's port A, whose commands are at CLOCKAT+2
CLOCK   equ $24
HARDDISK equ $87
ATTRIBUTE equ $F200
ROW     equ $F201
        include "common.asm"

board:  ld a,READY
        out (SYSTEM),a
        ld hl,crt
        ld bc,16*256+0
.crt:   ld a,c
        out (CRTC),a
        ld a,(hl)
        inc hl
        out (CRTC+1),a
        inc c
        djnz .crt
        ret
crt:    db 106,80,86,$99, 25,10,25,25, $78,15,$60,15, 0,0,0,0

; HL, a place in the picture's memory
place:  ld a,18
        out (CRTC),a
        ld a,h
        out (CRTC+1),a
        ld a,19
        out (CRTC),a
        ld a,l
        out (CRTC+1),a
        ld a,31                 ; no register: the address counts from now on
        out (CRTC),a
        ret
picture:
        ld hl,0
.fill:  call place
        ld a,l
        xor h
        xor $55
        out (CRTC+3),a
        inc hl
        bit 4,h
        jr z,.fill
        ld hl,0
        ld b,0
.check: call place
        in a,(CRTC+3)
        xor $55
        xor h
        cp l
        jr z,.good
        ld b,1
.good:  inc hl
        bit 4,h
        jr z,.check
        ld hl,0
.clear: call place
        ld a,' '
        bit 3,h
        jr z,.cell
        xor a
.cell:  out (CRTC+3),a
        inc hl
        bit 4,h
        jr z,.clear
        ld hl,0
        ld (CURSOR),hl
        ld (ROW),hl
        xor a
        ld (COLUMN),a
        ld (ATTRIBUTE),a
        ld a,b
        ret

putc:   push hl
        push de
        ld hl,(CURSOR)
        cp 10
        jr z,.line
        ld e,a
        call place
        ld a,e
        out (CRTC+3),a
        inc hl                  ; an attribute is one place further on
        push hl
        ld de,$800
        add hl,de
        call place
        ld a,(ATTRIBUTE)
        out (CRTC+3),a
        pop hl
        ld a,(COLUMN)
        inc a
        cp 72
        jr nz,.done
.line:  ld hl,(ROW)
        ld de,80
        add hl,de
        ld (ROW),hl
        xor a
.done:  ld (COLUMN),a
        ld (CURSOR),hl
        pop de
        pop hl
        ret

printer:
        out (PRINT),a
        ld a,READY-$08
        out (SYSTEM),a
        ld a,READY
        out (SYSTEM),a
        ret

extras: ld hl,t_printer
        call print
        in a,(SYSTEM)
        and $40                 ; busy
        call hex
        ld hl,t_second
        call print
        in a,(SIO2+2)
        call hex
        ld hl,t_hard
        call print
        in a,(HARDDISK)
        call hex
        ld hl,t_clock
        call print
        ld a,$0F
        out (CLOCKAT+2),a
        ld b,6                  ; the month, and down to the seconds
.clock: ld a,b
        inc a
        out (CLOCKAT),a
        in a,(CLOCK)
        call hex
        djnz .clock
        ld hl,t_looks
.look:  ld a,(hl)
        inc hl
        or a
        ret z
        cp $F0
        jr z,.other
        call putc
        jr .look
.other: ld a,(hl)
        inc hl
        ld (ATTRIBUTE),a
        jr .look
t_printer: db 10,"PRINTER ",0
t_second: db 10,"SECOND SIO ",0
t_hard: db 10,"HARD DISK ",0
t_clock: db 10,"CLOCK ",0
t_looks: db 10,"PLAIN ",$F0,1,"REVERSED",$F0,0,' ',$F0,2,"DIM",$F0,0,' ',$F0,4,"FLASHING",$F0,0,' ',$F0,8,"UNDERLINED",$F0,0,10,0
        ds $1000-$,$FF

; ---- the character ROM: 256 characters of 16 lines ----
        ds $200,0
        font 16, tall
        ds $200,0
        ds $200,$FF
        font 16, tall, inverse
        ds $200,$FF
