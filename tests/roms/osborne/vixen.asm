; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Osborne Vixen: 4K at F000 in the place of the monitor ROM, and behind it the letters for
; the character ROM, line by line. While a program runs in the ROM it reads the ROM there, and otherwise the picture;
; what it writes always goes to the picture. The ROM tests the RAM, the picture's with a copy of the test in the RAM, and both
; 8155s' memories, counts pictures by their interrupt, prints by the 8251 and the 8155's timer, tries the disk controller,
; shows the character sets, sounds the beeper, and then writes each key's line and bit.
        cpu z80
FDC     equ $00
COMMAND equ $04                 ; bit 0 lets the picture's end interrupt; read, bit 2 is that
SYSTEM  equ $08                 ; the first 8155's data; which of its bytes, at SYSTEM+4, or registers, at +5
PORTS   equ $20                 ; the second's: which byte, or register at +1, and the data at +8
SERIAL  equ $30                 ; and its commands
SCREEN  equ $F000
WIDTH   equ 128
WRAP    equ 72
CELLS   equ $1000
HIGH    equ $C000
VARS    equ $E000
CURSOR  equ VARS
COLUMN  equ VARS+2
TICKS   equ VARS+3              ; and a byte
LINES   equ 8
HELD    equ VARS+16
STACK   equ $EF00

        org $F000
        di
        ld hl,$0000
        ld de,$F000
        exx
        ld hl,$0000
        ld de,$F000
        ld ix,.low
        jp ramtest
.low:   ld sp,STACK
        push af
        ld a,$C3                ; the interrupt's routine is in the RAM
        ld ($38),a
        ld hl,tick
        ld ($39),hl
        ld hl,highcode
        ld de,HIGH
        ld bc,highend-highcode
        ldir
        call HIGH
        push af
        ld e,0
        ld c,SYSTEM             ; the 8155s' 256 bytes each
        ld b,SYSTEM+4
        call memory
        ld c,PORTS+8
        ld b,PORTS
        call memory
        push de
        ld hl,SCREEN            ; an LDIR would read the ROM
        ld (CURSOR),hl
        xor a
        ld (COLUMN),a
.wipe:  ld (hl),' '
        inc hl
        ld a,h
        or a
        jr nz,.wipe

; ---- the first 8155: port A takes the keys, B gives their lines, C the drives, the character set and the beeper ----
        ld hl,setup
.setup: ld c,(hl)
        inc hl
        ld a,c
        or a
        jr z,.set
        ld a,(hl)
        inc hl
        out (c),a
        jr .setup
.set:   ld hl,t_title
        call print
        pop de
        pop bc
        pop af
        call verdict
        ld hl,t_picture
        call print
        ld a,b
        call verdict
        ld hl,t_small
        call print
        ld a,e
        call verdict

        ld hl,t_loops
        call print
        im 1
        ld a,1
        out (COMMAND),a
        ei
        ld de,TICKS
        ld a,(de)
.edge:  ld b,a
        ld a,(de)
        cp b
        jr z,.edge
        ld b,a
        ld hl,0
.count: inc hl                  ; loops of 29 cycles in a picture
        ld a,(de)
        cp b
        jr z,.count
        call hexword

        ld hl,t_serial
        call print
        in a,(SERIAL+1)
        call hex
        ld hl,t_line
.print: ld a,(hl)
        or a
        jr z,.printed
        out (SERIAL),a
.sent:  in a,(SERIAL+1)
        and 4
        jr z,.sent
        inc hl
        jr .print
.printed:
        ld hl,t_disk
        call print
        ld a,$A5
        out (FDC+1),a
        ld a,$3C
        out (FDC+2),a
        in a,(FDC+1)
        call hex
        in a,(FDC+2)
        call hex
        ld hl,t_looks
        call print

; ---- port C: the beeper, then with it the second set, and the whole screen inverse ----
        ld hl,modes
.mode:  ld a,3
        out (SYSTEM+5),a
        ld a,(hl)
        inc hl
        or a
        jr z,.shown
        out (SYSTEM),a
        ld b,12
.show:  halt
        djnz .show
        jr .mode
.shown: ld hl,t_keys
        call print
        jp matrix

; The port C of $FF is all off.
modes:  db $DF,$FF,$EF,$E7,$FF,0

readline:
        push bc
        ld a,2
        out (SYSTEM+5),a
        ld b,c
        ld a,$FE
        inc b
.shift: dec b
        jr z,.there
        rlca
        jr .shift
.there: out (SYSTEM),a
        ld a,1
        out (SYSTEM+5),a
        in a,(SYSTEM)
        pop bc
        ret

; 256 bytes behind two ports: B which, C the data. E is 1 after a fault
memory: ld d,0
.fill:  push bc
        ld c,b
        out (c),d
        pop bc
        ld a,d
        xor $5A
        out (c),a
        inc d
        jr nz,.fill
.check: push bc
        ld c,b
        out (c),d
        pop bc
        in a,(c)
        xor $5A
        cp d
        jr z,.good
        ld e,1
.good:  inc d
        jr nz,.check
        ret

tick:   push af
        xor a                   ; ends the interrupt
        out (COMMAND),a
        inc a
        out (COMMAND),a
        ld a,(TICKS)
        inc a
        ld (TICKS),a
        pop af
        ei
        reti

setup:  db SYSTEM+5,0, SYSTEM,$0E, SYSTEM+5,3, SYSTEM,$FF, SYSTEM+5,2, SYSTEM,$FF
        db PORTS+1,0, PORTS+8,$0F, PORTS+1,3, PORTS+8,$0D, PORTS+1,4, PORTS+8,26, PORTS+1,5, PORTS+8,$40
        db PORTS+1,0, PORTS+8,$CF
        db SERIAL+1,0, SERIAL+1,0, SERIAL+1,0, SERIAL+1,$40, SERIAL+1,$4E, SERIAL+1,$27, 0

; Copied to HIGH, from where F000 is the picture
highcode:
        ld hl,SCREEN
        ld de,$1000
        exx
        ld hl,SCREEN
        ld de,$1000
        ld ix,HIGH+highback-highcode
        jr ramtest
highback:
        ret
        include "../common/z80_ram.asm"
highend:
        include "../common/z80_print.asm"
        include "../common/z80_cells.asm"
        include "../common/z80_matrix.asm"

t_title: db "TEST ROM - OSBORNE VIXEN",10,"RAM ",0
t_picture: db 10,"PICTURE ",0
t_small: db 10,"SMALL RAM ",0
t_loops: db 10,"LOOPS ",0
t_serial: db 10,"SERIAL ",0
t_line: db "A LINE FOR THE PRINTER",13,10,0
t_disk: db 10,"DISK ",0
t_looks: db 10,"PLAIN ",'I'+128,'N'+128,'V'+128,'E'+128,'R'+128,'S'+128,'E'+128,10,0
t_keys: db 10,"KEYS ",0
        ds SCREEN+$1000-$,$FF

; ---- the character ROM: a character's first line, and then the next. The second set is a line lower ----
        ds 128,0
        font 128, lines
        ds $380,0
        ds 256,0
        font 128, lines
        ds $300,0
