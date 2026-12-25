; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Osborne 1: 4K in the place of the monitor ROM, and behind it the letters for the character ROM,
; line by line. It tests the RAM, that behind the ROM and its devices too, and the attributes' memory, counts pictures by
; the video 6821's interrupt, tries the other 6821, the serial chip and the disk controller, shows the two attributes, sounds the
; beeper, looks for a SCREEN-PAC, and then writes each key's line and bit.
        cpu z80
FDC     equ $2100               ; the devices are in the memory, with the ROM
KEYS    equ $2200               ; the lines are address bits
PAC     equ $2400
IEEE    equ $2900
SERIAL  equ $2A00
VIDEO   equ $2C00
ROMIN   equ 0                   ; the ports only count as addresses
ROMOUT  equ 1
LOOKIN  equ 2
LOOKOUT equ 3
SCREEN  equ $F000
WIDTH   equ 128
WRAP    equ 48
CELLS   equ $1000
HIGH    equ $C000
VARS    equ $E000
CURSOR  equ VARS
COLUMN  equ VARS+2
TICKS   equ VARS+3              ; and a byte
FAULT   equ VARS+5
HELD    equ VARS+16
LINES   equ 8
STACK   equ $EF00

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
        ds $38-$,0
        jp tick

start:  ld hl,lowcode
        ld de,HIGH
        ld bc,lowend-lowcode
        ldir
        call HIGH
        push af

; ---- the attributes: one bit for each of the screen's bytes ----
        out (LOOKIN),a
        ld hl,SCREEN
.mark:  ld a,l
        xor h
        rrca
        ld (hl),a
        inc hl
        ld a,h
        or a
        jr nz,.mark
        ld hl,SCREEN
        ld e,0
.look:  ld a,l
        xor h
        rrca
        or $7F                  ; the others read high
        cp (hl)
        jr z,.same
        ld e,1
.same:  ld (hl),0
        inc hl
        ld a,h
        or a
        jr nz,.look
        out (LOOKOUT),a
        push de
        call clear

; ---- the 6821 of the video: the first column and row, and the picture's end ----
        ld hl,VIDEO+1
        ld (hl),0
        ld a,$FF
        ld (VIDEO),a
        ld (hl),$07             ; its line's rising edge interrupts
        ld a,$EA                ; the counter is 11 further by then
        ld (VIDEO),a
        ld hl,VIDEO+3
        ld (hl),0
        ld a,$FF
        ld (VIDEO+2),a
        ld (hl),$04
        xor a
        ld (VIDEO+2),a

        ld hl,t_title
        call print
        pop de
        pop bc
        pop af
        push de
        call verdict
        ld hl,t_low
        call print
        ld a,b
        call verdict
        ld hl,t_look
        call print
        pop de
        ld a,e
        call verdict

        ld hl,t_loops
        call print
        im 1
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

; ---- the other 6821, of the IEEE-488 port: one port gives, the other takes ----
        ld hl,t_ieee
        call print
        ld hl,IEEE+1
        ld (hl),0
        ld a,$FF
        ld (IEEE),a
        ld (hl),4
        ld a,$5A
        ld (IEEE),a
        ld a,(IEEE)
        call hex
        ld a,4
        ld (IEEE+3),a
        ld a,(IEEE+2)
        call hex

; ---- the serial chip, and the disk controller ----
        ld hl,t_serial
        call print
        ld a,3
        ld (SERIAL),a
        ld a,$15
        ld (SERIAL),a
        ld a,(SERIAL)
        call hex
        ld hl,t_disk
        call print
        ld a,$A5
        ld (FDC+1),a
        ld a,$3C
        ld (FDC+2),a
        ld a,(FDC+1)
        call hex
        ld a,(FDC+2)
        call hex

; ---- how it looks: a bit in the character underlines, and one beside it makes it bright ----
        ld hl,t_dim
        call print
        ld hl,t_line
.line:  ld a,(hl)
        inc hl
        or a
        jr z,.lined
        or $80
        call putc
        jr .line
.lined: ld a,' '
        call putc
        ld de,(CURSOR)
        ld hl,t_bright
        call print
        ex de,hl
        ld b,6
        out (LOOKIN),a
.bright:
        ld (hl),$80
        inc hl
        djnz .bright
        out (LOOKOUT),a

; ---- the beeper, whose tone is the picture's lines ----
        ld a,$20
        ld (VIDEO+2),a
        ld b,15
.beep:  halt
        djnz .beep
        xor a
        ld (VIDEO+2),a

; ---- a SCREEN-PAC pulls a line down, and shows twice the columns ----
        ld hl,t_pac
        call print
        ld a,(PAC)
        call hex
        ld a,(PAC)
        and 4
        jr nz,.none
        ld a,1
        ld (PAC),a
.none:  ld hl,t_keys
        call print
        jp matrix

readline:
        push bc
        ld b,c
        ld hl,KEYS
        ld l,1
        inc b
.shift: dec b
        jr z,.there
        sla l
        jr .shift
.there: ld a,(hl)
        pop bc
        ret

tick:   push af
        ld a,(VIDEO)            ; ends the interrupt
        ld a,(TICKS)
        inc a
        ld (TICKS),a
        pop af
        ei
        reti

; Copied to HIGH: the 16K behind the ROM and the devices. A: the verdict.
lowcode:
        out (ROMOUT),a
        ld hl,0
        ld de,$4000
        exx
        ld hl,0
        ld de,$4000
        ld ix,HIGH+lowback-lowcode
        jr ramtest
lowback:
        out (ROMIN),a
        ret
        include "../common/z80_ram.asm"
lowend:
        include "../common/z80_print.asm"
        include "../common/z80_cells.asm"
        include "../common/z80_matrix.asm"

t_title: db "TEST ROM - OSBORNE 1",10,"RAM ",0
t_low:  db 10,"LOW RAM ",0
t_look: db 10,"ATTRIBUTES ",0
t_loops: db 10,"LOOPS ",0
t_ieee: db 10,"IEEE ",0
t_serial: db 10,"SERIAL ",0
t_disk: db 10,"DISK ",0
t_dim:  db 10,"DIM ",0
t_line: db "UNDERLINED",0
t_bright: db "BRIGHT",0
t_pac:  db 10,"SCREEN-PAC ",0
t_keys: db 10,10,"KEYS ",0
        ds $1000-$,$FF

; ---- the character ROM: a character's first line, and then the next ----
        ds 128,0
        font 128, lines
        ds $380,0
