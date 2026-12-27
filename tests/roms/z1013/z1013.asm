; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Robotron Z 1013: 2K in the monitor's place at F000, where the processor arrives after
; running through the empty bus from 0000. It writes:
;   whether the first 1K of RAM is good, and where the RAM ends (0400, 4000 or EC00, the screen);
;   whether the screen's 1K is good; three tones on the tape output; all the 256 characters;
;   and the keyboard's eight columns, each the last reading of its four rows that wasn't F.
        cpu z80
SCREEN  equ $EC00
COLUMNS equ 32
PIO_B   equ 2                   ; port B: rows in bits 0-3, the tape's output is bit 7
PIO_B_CONTROL equ 3
COLUMN  equ 8                   ; the keyboard's column
STACK   equ $00B0
VAR     equ $00C0
CURSOR  equ VAR
LINE    equ VAR+2               ; where the cursor's line starts
KEYSAT  equ VAR+4               ; where the keys are shown
SEEN    equ VAR+6               ; the keyboard's columns

        org $F000
start:  di
        ld hl,$0000             ; the first 1K, which every model has
        ld de,$0400
        exx
        ld hl,$0000
        ld de,$0400
        exx
        ld ix,.tested
        jp ramtest
.tested:
        ld sp,STACK
        push af
        ld hl,SCREEN
        ld de,$0400
        exx
        ld hl,SCREEN
        ld de,$0400
        exx
        ld ix,.screen
        jp ramtest
.screen:
        push af
        ld hl,SCREEN
.clear: ld (hl),' '
        inc hl
        ld a,h
        cp $F0
        jr nz,.clear
        ld hl,SCREEN
        ld (CURSOR),hl
        ld (LINE),hl
        ld hl,t_title
        call print
        ld hl,$0400             ; where does the RAM end?
        ld (hl),$55
        ld a,(hl)
        cp $55
        jr nz,.end
        ld hl,$4000
        ld (hl),$55
        ld a,(hl)
        cp $55
        jr nz,.end
        ld hl,SCREEN
.end:   call hexword
        ld a,' '
        call putc
        pop bc                  ; the screen's verdict
        pop af                  ; the RAM's
        push bc
        call verdict
        ld hl,t_screen
        call print
        pop af
        call verdict

; ---- three tones on the tape's output ----
        ld a,$CF                ; port B bit by bit: the rows and the tape's input are inputs
        out (PIO_B_CONTROL),a
        ld a,$4F
        out (PIO_B_CONTROL),a
        ld hl,t_sound
        call print
        ld c,3
        ld a,120
.tone:  push af
        ld e,a
        ld d,200
.pulse: ld a,$80
        out (PIO_B),a
        ld b,e
.high:  djnz .high
        xor a
        out (PIO_B),a
        ld b,e
.low:   djnz .low
        dec d
        jr nz,.pulse
        pop af
        srl a
        dec c
        jr nz,.tone

; ---- all the characters ----
        ld hl,SCREEN+8*COLUMNS
        xor a
.all:   ld (hl),a
        inc hl
        inc a
        jr nz,.all

        ld hl,SEEN
        ld b,8
.none:  ld (hl),$0F
        inc hl
        djnz .none
        ld hl,t_keys
        call print
        ld hl,(CURSOR)
        ld (KEYSAT),hl
        ld hl,t_done
        call print

keys:   ld hl,(KEYSAT)
        ld (CURSOR),hl
        ld ix,SEEN
        ld c,0
.column:
        ld a,c
        out (COLUMN),a
        in a,(PIO_B)
        and $0F
        cp $0F
        jr z,.idle
        ld (ix+0),a
.idle:  ld a,(ix+0)
        call hex
        inc ix
        inc c
        ld a,c
        cp 8
        jr nz,.column
        jr keys

putc:   push hl
        push de
        push af
        cp 10
        jr z,.next
        ld hl,(CURSOR)
        ld (hl),a
        inc hl
        jr .set
.next:  ld hl,(LINE)
        ld de,COLUMNS
        add hl,de
        ld (LINE),hl
.set:   ld (CURSOR),hl
        pop af
        pop de
        pop hl
        ret

t_title: db "VITRINE TEST ROM - Z 1013",10,10,"RAM 0000 TO ",0
t_screen: db 10,"SCREEN AT EC00 ",0
t_sound: db 10,"SOUND: THREE TONES",0
t_keys: db 10,10,10,10,10,10,10,10,10,10,10,10,10,"KEYS ",0
t_done: db 10,10,"DONE",0

        include "../common/z80_print.asm"
        include "../common/z80_ram.asm"
