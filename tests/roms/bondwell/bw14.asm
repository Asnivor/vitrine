; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Bondwell 12 and 14: 4K in the place of the start-up ROM, with the letters for the character
; ROM behind it. It tests the RAM in its banks and the picture's, sets up the 6845, measures the timer, sends by the
; serial chip and to the printer, asks the disk controller for the state of an empty drive, plays the converter, and then writes
; the nine bits of each key.
        cpu z80
LATCH   equ $00                 ; eight latches: an even port clears one, an odd one sets it
CRTC    equ $10
FDC     equ $20
PIA     equ $30
SIOA    equ $40                 ; and its commands
SIOB    equ $42
DAC     equ $50
TIMER   equ $60
SCREEN  equ $F800
WIDTH   equ 80
WRAP    equ 72
CELLS   equ 2000
HIGH    equ $C000
VARS    equ $F000
CURSOR  equ VARS
COLUMN  equ VARS+2
FAULT   equ VARS+3
BANKS   equ VARS+4              ; what was found in each
STACK   equ $F7F0

        org $0000
        di
        ld hl,$8000
        ld de,$7800
        exx
        ld hl,$8000
        ld de,$7800
        ld ix,.high
        jp ramtest
.high:  ld sp,STACK
        ld (FAULT),a
        ld hl,lowcode
        ld de,HIGH
        ld bc,lowend-lowcode
        ldir
        call HIGH
        ld hl,SCREEN
        ld de,$800
        exx
        ld hl,SCREEN
        ld de,$800
        ld ix,.picture
        jp ramtest
.picture:
        push af
        call clear

; ---- the 6845: 113 characters by 271 lines, of which 80 by 25 rows of nine ----
        ld hl,crt
        ld bc,CRTC              ; B counts the registers
.crt:   out (c),b
        ld a,(hl)
        inc hl
        out (CRTC+1),a
        inc b
        ld a,b
        cp 16
        jr nz,.crt

        ld hl,t_title
        call print
        ld a,(FAULT)
        call verdict
        ld c,1
        ld hl,BANKS+1
.bank:  push hl
        ld hl,t_bank
        call print
        ld a,c
        add a,'0'
        call putc
        ld a,' '
        call putc
        pop hl
        ld a,(hl)
        inc hl
        call verdict
        inc c
        ld a,c
        cp 4
        jr nz,.bank
        ld hl,t_picture
        call print
        pop af
        call verdict

; ---- the PIA: port A is read; port B and both control lines give ----
        xor a
        out (PIA+1),a
        out (PIA+3),a
        out (PIA),a
        ld a,$FF
        out (PIA+2),a
        ld a,$3C
        out (PIA+1),a
        out (PIA+3),a

; ---- the timer: how far it goes in 1000 loops of 24 cycles ----
        ld hl,t_timer
        call print
        ld a,$B4
        out (TIMER+3),a
        xor a
        out (TIMER+2),a
        out (TIMER+2),a
        ld bc,1000
.loop:  dec bc
        ld a,b
        or c
        jp nz,.loop
        ld a,$80
        out (TIMER+3),a
        in a,(TIMER+2)
        ld e,a
        in a,(TIMER+2)
        ld d,a
        ld hl,0
        or a
        sbc hl,de
        call hexword

; ---- the serial ports: 1.8432 MHz by 12, and 16 clocks a bit ----
        ld a,$36
        out (TIMER+3),a
        ld a,12
        out (TIMER),a
        xor a
        out (TIMER),a
        ld a,$76
        out (TIMER+3),a
        ld a,12
        out (TIMER+1),a
        xor a
        out (TIMER+1),a
        ld hl,siosetup
        ld bc,(sioend-siosetup)*256+SIOA+1
        otir
        ld hl,siosetup
        ld bc,(sioend-siosetup)*256+SIOB+1
        otir
        ld hl,t_serial
        call print
        ld a,'S'
        out (SIOA),a
        ld hl,0
.sent:  inc hl
        ld a,1
        out (SIOA+1),a
        in a,(SIOA+1)
        rra
        jr nc,.sent
        call hexword

; ---- the printer ----
        ld hl,t_lines
        call print
        in a,(PIA)
        and $07                 ; ready, no fault, no paper
        call hex
        ld hl,t_line
.print: ld a,(hl)
        or a
        jr z,.printed
        out (PIA+2),a
        ld a,$34
        out (PIA+1),a
        ld a,$3C
        out (PIA+1),a
        inc hl
        jr .print
.printed:

; ---- the disk controller: what does it know of a drive with nothing in it? ----
        ld hl,t_disk
        call print
        out (LATCH+11),a        ; a motor
        ld a,4
        call fdcout
        ld a,1
        call fdcout
        call fdcin
        call hex
        in a,(PIA)
        and $08
        call hex
        out (LATCH+10),a

; ---- the converter: a saw, a square, and a falling saw ----
        ld hl,t_sound
        call print
        ld de,60
.saw:   ld b,0
.up:    ld a,b
        out (DAC),a
        add a,8
        ld b,a
        ld c,12
.hold:  dec c
        jr nz,.hold
        ld a,b
        or a
        jr nz,.up
        dec e
        jr nz,.saw
        ld e,90
.square:
        ld a,$FF
        call .half
        xor a
        call .half
        dec e
        jr nz,.square
        jr .quiet
.half:  out (DAC),a
        ld b,0
.wait:  djnz .wait
        ret
.quiet: ld a,$80
        out (DAC),a
        out (LATCH+9),a         ; the keyboard's lamp
        ld hl,t_keys
        call print

; ---- the keyboard: nine bits by a clock of ours ----
key:    in a,(PIA)
        and $20
        jr z,key
        ld hl,0
        ld b,9
.bit:   in a,(PIA)
        add a,a
        add a,a                 ; the carry has it
        rr h
        rr l
        ld a,$34
        out (PIA+3),a
        ld a,$3C
        out (PIA+3),a
        djnz .bit
        ld b,7
.shift: srl h
        rr l
        djnz .shift
        call hexword
        ld a,' '
        call putc
.up:    in a,(PIA)
        and $20
        jr nz,.up
        jr key

fdcout: push af
.wait:  in a,(FDC)
        and $C0
        cp $80
        jr nz,.wait
        pop af
        out (FDC+1),a
        ret
fdcin:  in a,(FDC)
        and $C0
        cp $C0
        jr nz,fdcin
        in a,(FDC+1)
        ret

crt:    db 112,80,90,$2A, 29,1,25,26, 0,8,$20,8, 0,0,0,0
siosetup:
        db $18, 4,$44, 5,$68, 1,$00
sioend:

; Copied to HIGH: the lower half's three banks, with the ROM away.
lowcode:
        ld c,1
.bank:  ld a,c
        call HIGH+.choose-lowcode
        ld hl,0
        ld de,$8000
        exx
        ld hl,0
        ld de,$8000
        exx
        push bc
        ld ix,HIGH+.tested-lowcode
        jr ramtest
.tested:
        exx
        pop bc
        ld hl,BANKS
        ld b,0
        add hl,bc
        ld (hl),a
        inc c
        ld a,c
        cp 4
        jr nz,.bank
        xor a
.choose:
        rra
        out (LATCH),a           ; (which is bank 0's first latch, cleared)
        jr nc,.first
        out (LATCH+1),a
.first: rra
        out (LATCH+2),a
        ret nc
        out (LATCH+3),a
        ret
        include "../common/z80_ram.asm"
lowend:
        include "../common/z80_print.asm"
        include "../common/z80_cells.asm"

t_title: db "TEST ROM - BONDWELL",10,"RAM ",0
t_bank: db 10,"BANK ",0
t_picture: db 10,"PICTURE ",0
t_timer: db 10,"TIMER ",0
t_serial: db 10,"SERIAL ",0
t_lines: db 10,"PRINTER ",0
t_disk: db 10,"DISK ",0
t_sound: db 10,"SOUND",10,0
t_line: db "A LINE FOR THE PRINTER",13,10,0
t_keys: db "KEYS ",0
        ds $1000-$,$FF

; ---- the character ROM: 256 characters of 16 lines, of which nine show ----
        ds $201,0
        font 16
        ds $1FF,0
        ds $201,$FF             ; the other half, inverse
        font 16, inverse
        ds $1FF,$FF
