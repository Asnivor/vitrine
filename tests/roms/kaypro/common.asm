; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; What the test ROMs of both of Kaypro's boards do. It tests the RAM, also behind the ROM, and the picture's, times the first
; serial port, seeks on a drive with nothing in it and waits for the disk controller as the real ROM does, by HALT and an NMI,
; prints a line, and then writes what the keyboard sends, by the SIO's interrupts.
; The including file has: YEAR; SYSTEM, a port, and what goes to it with the ROM (READY), without it (ROMOUT), and for the first
; drive with its motor on (DRIVE); `board`, which sets that port up; `picture`, which tests and clears the picture's memory and
; gives the verdict in A; `putc`; `printer`, which prints A; `extras`, which shows what the board has besides.
RATE    equ $00
SIOA    equ $04
SIOB    equ $05                 ; the keyboard; both have their commands two ports further on
FDC     equ $10
HIGH    equ $C000
VECTORS equ $F000
CURSOR  equ $F100
COLUMN  equ $F102
WAITING equ $F103               ; what came from the keyboard: how many, and they
CAME    equ $F104
STACK   equ $FF00

        org $0000
        di
        ld hl,$4000
        ld de,$C000
        exx
        ld hl,$4000
        ld de,$C000
        ld ix,.high
        jp ramtest
.high:  ld sp,STACK
        push af
        jp start
        ds $66-$,0
        retn                    ; the disk controller's

start:  call board
        ld hl,lowcode
        ld de,HIGH
        ld bc,lowend-lowcode
        ldir
        call HIGH
        push af
        call picture
        push af
        ld hl,t_title
        call print
        pop bc
        pop de
        pop af
        call verdict
        ld hl,t_low
        call print
        ld a,d
        call verdict
        ld hl,t_picture
        call print
        ld a,b
        call verdict

; ---- the serial port at 9600 baud: how long two characters take, in loops of 25 cycles ----
        ld a,14
        out (RATE),a
        ld hl,siosetup
        ld bc,(sioend-siosetup)*256+SIOA+2
        otir
        ld hl,siosetup
        ld bc,(sioend-siosetup)*256+SIOB+2
        otir
        ld hl,t_serial
        call print
        ld a,'A'
        out (SIOA),a
.empty: in a,(SIOA+2)
        and 4
        jr z,.empty
        ld a,'B'
        out (SIOA),a
        ld hl,0
.sent:  inc hl
        in a,(SIOA+2)
        and 4
        jr z,.sent
        call hexword

; ---- the disk controller: a seek ends with an interrupt, which is an NMI while the CPU halts ----
        ld hl,t_disk
        call print
        ld a,DRIVE
        out (SYSTEM),a
        xor a
        out (FDC+1),a
        ld a,5
        out (FDC+3),a
        ld a,$1B
        out (FDC),a
        halt
        in a,(FDC)
        call hex
        in a,(FDC+1)
        call hex
        ld a,READY
        out (SYSTEM),a

        ld hl,t_line
.print: ld a,(hl)
        or a
        jr z,.printed
        call printer
        inc hl
        jr .print
.printed:
        call extras

        ld hl,came
        ld (VECTORS+16),hl
        ld a,VECTORS/256
        ld i,a
        im 2
        xor a
        ld (WAITING),a
        ld a,2                  ; the keyboard's channel has the vector
        out (SIOB+2),a
        ld a,16
        out (SIOB+2),a
        ld a,1
        out (SIOB+2),a
        ld a,$18
        out (SIOB+2),a
        ei
        ld a,4                  ; which the keyboard answers by a beep, and itself
        out (SIOB),a
        ld hl,t_keys
        call print
key:    ld a,(WAITING)
        or a
        jr z,key
        di
        dec a
        ld (WAITING),a
        ld b,a
        ld a,(CAME)
        push af
        inc b
        ld hl,CAME
.shift: inc hl
        ld a,(hl)
        dec hl
        ld (hl),a
        inc hl
        djnz .shift
        ei
        pop af
        call hex
        jr key

came:   push af
        push hl
        ld hl,WAITING
        inc (hl)
        ld a,(hl)
        add a,CAME&255
        dec a
        ld l,a
        in a,(SIOB)
        ld (hl),a
        pop hl
        pop af
        ei
        reti

siosetup:
        db $18, 4,$44, 3,$C1, 5,$68, 1,$00
sioend:

; Copied to HIGH: the 16K behind the ROM and the picture. A: the verdict.
lowcode:
        ld a,ROMOUT
        out (SYSTEM),a
        ld hl,0
        ld de,$4000
        exx
        ld hl,0
        ld de,$4000
        ld ix,HIGH+lowback-lowcode
        jr ramtest
lowback:
        ld b,a
        ld a,READY
        out (SYSTEM),a
        ld a,b
        ret
        include "../common/z80_ram.asm"
lowend:
        include "../common/z80_print.asm"

t_title: db "TEST ROM - KAYPRO OF 198",YEAR,10,"RAM ",0
t_low:  db 10,"LOW RAM ",0
t_picture: db 10,"PICTURE ",0
t_serial: db 10,"SERIAL ",0
t_disk: db 10,"DISK ",0
t_line: db "A LINE FOR THE PRINTER",13,10,0
t_keys: db 10,"KEYS ",0
