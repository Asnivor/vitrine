; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Partner 01.01: 8K, whose second 4K and a half are at E800 and whose first 2K are at 0 too.
        cpu z80
CRT     equ $D800
MAP     equ $DA00               ; which memory each 2K of the addresses goes to, in the upper half
DMA     equ $DB00
MODULE  equ $DE00               ; the module in the windows, by the bit that is low
DISKS   equ $FD
COLOUR  equ $FB
DISK    equ $DC00
COLOUR_OFF equ $DC00            ; bit 7
TIMER   equ $DD00               ; four addresses a register
KEY_OUT equ $D900
KEY_IN  equ $D900+1
KEY_C   equ $D900+2
KEY_CONTROL equ $D900+3
KEY_MODE equ $8A
PARAMETER4 equ $D9
NORMAL  equ $8C                 ; the colour board lets the machine's own characters through
RAM_FIRST equ 8
RAM_END equ $D8
        org $E000
        jp start                ; at 0
        ds $2D
        jp tick                 ; RST 6, as the 8275's picture ends
        ds $E800-$E033,$FF
start:
        include "text.asm"

title:  db "VITRINE TEST ROM - PARTNER 01.01",0

tick:   push hl
        ld hl,(TICKS)
        inc hl
        ld (TICKS),hl
        pop hl
        ei
        ret

extra:  call say
        db 1,5,"LOW 2K OF RAM ",0
        ld a,$10
        ld (MAP),a
        ld h,0
        ld b,8
        call region
        call verdict
        call say
        db 1,6,"BASIC ROM ",0
        ld a,$60
        ld (MAP),a
        ld a,($A000)
        cp 'B'
        call verdict
        ld a,$20                ; the module's ROM at E000
        ld (MAP),a
        call say
        db 1,7,"DISK MODULE: ",0
        ld a,DISKS
        ld (MODULE),a
        ld a,($E000)
        cp 'D'
        ld hl,t_none
        jp nz,.no_disks
        ld a,$5A                ; two of the WD1793's registers
        ld (DISK+1),a
        cpl
        ld (DISK+2),a
        ld a,(DISK+1)
        ld b,a
        ld a,(DISK+2)
        add a,b
        inc a
        call verdict
        jp .colour
.no_disks: call print
.colour: call say
        db 1,8,"COLOUR BOARD: ",0
        ld a,COLOUR
        ld (MODULE),a
        ld a,($E000)
        cp 'C'
        ld hl,t_none
        jp nz,.no_colour
        ld a,$A0                ; its RAM at 8000
        ld (MAP),a
        ld h,$80
        ld b,$90
        call region
        call verdict
        ld hl,$8000             ; its characters: four dots of two in a byte
.dots:  ld a,l
        rrca
        rrca
        rrca
        xor l
        xor h
        ld (hl),a
        inc hl
        ld a,h
        cp $90
        jp nz,.dots
        ld hl,CELLS+20*COLUMNS+1
        ld b,8                  ; the eight backgrounds, by the three pins
        ld de,backgrounds
.field: ld a,(de)
        inc de
        ld (hl),a
        inc hl
        ld c,8
        ld a,'@'
.cell:  ld (hl),a
        inc hl
        inc a
        dec c
        jp nz,.cell
        dec b
        jp nz,.field
        ld (hl),NORMAL
        ld a,$20
        ld (MAP),a
        xor a
        ld (COLOUR_OFF),a
        ld hl,TIMER+12          ; its three voices
        ld (hl),$36
        ld (hl),$76
        ld (hl),$B6
        ld bc,4545
        ld de,TIMER
        call pitch
        ld bc,3608
        call pitch
        ld bc,3034
        call pitch
        call pause
        ld (hl),$30
        ld (hl),$70
        ld (hl),$B0
        jp .timed
.no_colour: call print
.timed: xor a
        ld (MAP),a
        cpl
        ld (MODULE),a
        call say
        db 1,9,"BEEPER, AND INTERRUPTS: ",0
        ld hl,0
        ld (TICKS),hl
        xor a
        ld (KEY_C),a            ; bit 1 low: a line of the 8275's row counter is heard
        ei
        call pause
        di
        ld a,2
        ld (KEY_C),a
        ld a,(TICKS)
        jp hex

pitch:  ld a,c
        ld (de),a
        ld a,b
        ld (de),a
        ld a,e
        add a,4
        ld e,a
        ret

pause:  ld bc,$6000
.wait:  dec bc
        ld a,b
        or c
        jp nz,.wait
        ret
backgrounds: db $80,$84,$88,$81,$85,$89,$8D,$8C
t_none: db "NONE",0
