; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Nascom 1 and 2, in the 1K that the smallest of their monitors has. It tests the picture's RAM
; and the rest, looks for the BASIC's ROM, tries the PIO, counts loops while the tape's UART sends a character, shows every
; character and then each key as it is pressed.
        cpu z80
KEYBOARD equ 0                  ; read: a row; written: bit 0 falls for the next, bit 1 for the first, bit 4 the tape's light
SEND    equ 1
STATUS  equ 2
PIO     equ 4                   ; A and B, then their controls
SCREEN  equ $0800
VARS    equ $0C00
key_wanted equ VARS+32
REPORT  equ $0C40
STACK   equ $1000
KEYLINES equ 8

        org $0000
        ld d,$08                ; the picture's, seen while it is tested
        ld c,$04
        ld ix,.picture
        jp ram_test
.picture:
        ld a,e
        ex af,af'
        ld h,$10                ; how much more is there?
        ld l,0
.size:  ld (hl),$5A
        ld a,(hl)
        cp $5A
        jr nz,.sized
        ld (hl),$A5
        ld a,(hl)
        cp $A5
        jr nz,.sized
        ld a,h
        add a,4
        ld h,a
        jr nz,.size
.sized: ld a,h
        sub $0C
        ld c,a
        ld d,$0C
        ld ix,tested
        jp ram_test

tested: ld sp,STACK
        push hl                 ; H = the page past the last
        ld a,e
        push af
        ld hl,REPORT
        ld (RPTR),hl
        ld hl,$0800
.clear: ld (hl),' '
        inc hl
        ld a,h
        cp $0C
        jr nz,.clear
        ld hl,t_title
        call print
        ex af,af'
        or a
        call verdict
        ld hl,t_ram
        call print
        pop af
        pop hl
        push af
        ld a,h
        call hex
        ld a,' '
        call putc
        pop af
        or a
        call verdict

        ld hl,t_basic
        call print
        ld hl,plain_keys
        ld a,($E000)
        cp 'B'
        ld de,t_none
        jr nz,.one
        ld a,($FFFF)
        cp 'C'
        jr nz,.one
        ld hl,two_keys
        ld de,t_good
.one:   ex de,hl
        call print
        ex de,hl
        ld de,key_wanted
        ld bc,KEYLINES
        ldir

        ld hl,t_pio
        call print
        ld a,$0F                ; A puts out what it is given, and B takes in
        out (PIO+2),a
        ld a,$4F
        out (PIO+3),a
        ld a,$A6
        out (PIO),a
        in a,(PIO)
        cp $A6
        jr nz,.pio
        in a,(PIO+1)
        inc a                   ; nothing is there
.pio:   call verdict

        ld hl,t_loops
        call print
        ld a,$10                ; the tape's light
        out (KEYBOARD),a
        ld a,$55
        out (SEND),a
        call empty
        out (SEND),a
        call empty
        call hex16
        xor a
        out (KEYBOARD),a

        ld hl,5<<8
        ld (CURSOR),hl
        ld b,0
.code:  ld a,b
        cp 13
        jr nz,.show
        ld a,' '
.show:  call putscr
        inc b
        jr nz,.code
        ld hl,t_done
        call print
.look:  call keys_look
        jr .look

; Waits until the UART can take a character; HL = how often it looked
empty:  ld hl,0
.look:  inc hl
        in a,(STATUS)
        and $40
        jr z,.look
        ret

        include "screen.asm"

t_title: db "TEST ROM - NASCOM",13,"PICTURE ",0
t_ram:  db ", RAM TO ",0
t_basic: db 13,"BASIC ",0
t_none: db "NONE",0
t_pio:  db ", PIO ",0
t_loops: db ", LOOPS ",0
t_done: db 13,"DONE",0
plain_keys: db $37,$7F,$7F,$7F,$7F,$3F,$3F,$3F
two_keys:   db $3F,$7F,$7F,$7F,$7F,$3F,$7F,$7F

        include "../common/z80_ram_test.asm"
        include "../common/z80_report.asm"
