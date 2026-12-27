; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own IPL ROM for the MZ-80B, MZ-2000 and MZ-2200, 2K. It tests the upper half of the memory, copies itself there and
; has the machine start again with that as the lower half, tests the other half, the text's memory and the graphics' planes;
; shows both widths, the planes and the colours; counts loops and the timer in a field; plays the speaker; and shows every key.
        cpu z80
PPI     equ $E0                 ; A the tape deck and bit 4 the reversed picture, B bit 0 the picture, C: 0 blank, 1 start again with the
                                ; RAM, 2 the speaker, 3 low resets
TIMER   equ $E4
PIO     equ $E8                 ; A, its control, B, its control
GATE    equ $F0
PAPER   equ $F4                 ; on an MZ-80B bit 0 of any of these four is the bank, 1 and 2 the planes shown
INK     equ $F5
PLANES  equ $F6
BANK    equ $F7
FIELD_PORT equ PPI+1
FIELD_BIT equ $01
VARS    equ $0900
OLD     equ VARS+8              ; 1: an MZ-80B
WIDE    equ VARS+9              ; $20: 80 columns
TEXT    equ VARS+10             ; what selects the text's memory
HELD    equ VARS+32
REPORT  equ $0A00
STACK   equ $1000
SCREEN  equ $D000
COLUMNS equ 40
PITCH   equ 40
ROWS    equ 25
LINES   equ 12

        org $0000
start:  jp first                ; in the copy: jp second
first:  ld a,$82
        out (PPI+3),a
        ld a,$08
        out (PPI+2),a
        ld a,$FF
        out (PPI),a
        ld d,$80
        ld c,$80
        ld ix,.tested
        jp ram_test
.tested:
        ld a,e
        ld hl,0
        ld de,$8000
        ld bc,$0800
        ldir
        ld ($8000+fault),a
        ld hl,second
        ld ($8001),hl
        ld a,$0A                ; go
        out (PPI+2),a
.wait:  jr .wait

fault:  db 0

second: ld a,$08
        out (PPI+2),a
        ld d,$80
        ld c,$80
        ld ix,.tested
        jp ram_test
.tested:
        ld sp,STACK
        ld a,(fault)
        or e
        push af
        ld hl,REPORT
        ld (RPTR),hl
        ld a,$0F
        out (PIO+1),a
        ld a,$CF
        out (PIO+3),a
        ld a,$FF
        out (PIO+3),a
        xor a
        ld (OLD),a
        ld (WIDE),a
        ld a,$80                ; an MZ-80B's graphics begin at E000 and not at C000
        out (PIO),a
        xor a
        out (BANK),a
        ld hl,$C123
        ld (hl),$5A
        ld a,(hl)
        cp $5A
        ld a,$C0
        jr nz,.new
        ld a,1
        ld (OLD),a
        ld a,$80
.new:   ld (TEXT),a
        out (PIO),a
        ld d,$D0
        ld c,$10
        ld ix,.text
        jp ram_test
.text:  push de
        ld hl,$D000
.blank: ld (hl),' '
        inc hl
        bit 5,h
        jr z,.blank
        ld a,(OLD)
        or a
        ld bc,$4001             ; three banks of 16K from 1, or two of 8K
        ld hl,$C003
        jr z,.banks
        ld bc,$2000
        ld hl,$E002
.banks: xor a
        ld e,a
        ld a,$80
        out (PIO),a
.bank:  ld a,c                  ; each is filled by itself, and has its own number at its beginning
        out (BANK),a
        push bc
        push hl
        push de
        ld d,h
        ld c,b
        ld ix,.each
        jp ram_test
.each:  ld a,e
        pop de
        or e
        ld e,a
        pop hl
        pop bc
        push hl
        ld l,0
        ld (hl),c
        pop hl
        inc c
        dec l
        jr nz,.bank
        dec c                   ; are they still there?
        ld a,c
        out (BANK),a
        ld a,(hl)
        cp c
        jr z,.last
        ld e,1
.last:  dec c
        ld a,c
        out (BANK),a
        ld a,(hl)
        cp c
        jr z,.planes
        ld e,1
.planes:
        push de
        ld a,7
        out (INK),a
        ld a,$06
        out (PLANES),a          ; on an MZ-80B both planes
        ld a,$40
        out (PIO),a

        ld hl,t_title
        call print
        ld a,(OLD)
        or a
        ld hl,t_old
        jr nz,.which
        ld hl,t_new
.which: call print
        ld hl,t_ram
        call print
        pop de
        pop bc
        pop af
        push de
        push bc
        or a
        call verdict
        ld hl,t_text
        call print
        pop de
        ld a,e
        or a
        call verdict
        ld hl,t_graphics
        call print
        pop de
        ld a,e
        or a
        call verdict
        ld hl,t_loops
        call print
        call count_field
        ld hl,t_timer
        call print
        ld a,$30                ; the first counter, once down from FFFF
        out (TIMER+3),a
        ld a,$FF
        out (TIMER),a
        out (TIMER),a
        out (GATE),a
        ld b,10
        call wait
        xor a
        out (TIMER+3),a
        in a,(TIMER)
        ld l,a
        in a,(TIMER)
        ld h,a
        call hex16
        ld hl,t_letters
        call print
        ld a,32
.letter:
        push af
        call putscr
        pop af
        inc a
        cp 96
        jr nz,.letter
        call bars
        ld hl,t_sound
        call print
        ld c,20
.pitch: ld d,200
.click: ld a,d
        and 1
        rlca
        rlca
        or $08
        out (PPI+2),a
        ld b,c
.hold:  djnz .hold
        dec d
        jr nz,.click
        ld a,c
        add a,25
        ld c,a
        cp 140
        jr c,.pitch
        ld hl,.shows            ; the planes and the colours by themselves
.show:  ld a,(hl)
        inc hl
        or a
        jr z,.shown
        ld c,a
        ld a,(hl)
        inc hl
        out (c),a
        ld b,8
        call wait
        jr .show
.shown: ld a,$20                ; 80 columns, reversed, no picture
        ld (WIDE),a
        call select
        ld a,$EF
        out (PPI),a
        ld b,8
        call wait
        ld a,$FF
        out (PPI),a
        ld a,$09
        out (PPI+2),a
        ld b,8
        call wait
        ld a,$08
        out (PPI+2),a
        xor a
        ld (WIDE),a
        call select
        ld hl,t_done
        call print
        jp matrix
.shows: db PLANES,1, PLANES,2, PLANES,4, PLANES,7, PAPER,1, INK,2, INK,$0F, PAPER,0, INK,7, PLANES,6, PLANES,7, 0

; Stripes in the lower half: each plane has the bit of its number in the column's
bars:   ld a,(OLD)
        or a
        ld hl,$C000+80*140
        ld c,1
        jr z,.plane
        ld hl,$E000+40*140
        ld c,0
.plane: push hl
        ld a,$80
        out (PIO),a
        ld a,c
        out (BANK),a
        ld de,40*50
.byte:  ld a,l
        rrca
        ld b,c
        inc b
.bit:   rrca
        djnz .bit
        sbc a,a
        bit 0,e                 ; every other byte in dots
        jr z,.plain
        and $55
.plain: ld (hl),a
        inc hl
        dec de
        ld a,d
        or e
        jr nz,.byte
        pop hl
        inc c
        ld a,(OLD)
        xor 1
        add a,a
        add a,2                 ; past 1, or past 3
        cp c
        jr nz,.plane
        jr select

cell:   push af
        ld a,(TEXT)
        out (PIO),a
        pop af
        ld (hl),a
select: ld a,(WIDE)
        out (PIO),a
        ret
readline:
        ld a,(WIDE)
        or $10
        or c
        out (PIO),a
        in a,(PIO+2)
        ret

t_title: db "VITRINE TESTS THE MZ-",0
t_old:  db "80B",0
t_new:  db "2000",0
t_ram:  db 13,"RAM 64K ",0
t_text: db 13,"TEXT RAM ",0
t_graphics: db 13,"GRAPHICS RAM ",0
t_loops: db 13,"LOOPS A FIELD ",0
t_timer: db 13,"TIMER ",0
t_letters: db 13,0
t_sound: db 13,"SOUND",0
t_done: db " DONE",13,0
        include "../common/z80_ram_test.asm"
        include "../common/z80_report.asm"
        include "../common/z80_field.asm"
        include "../common/z80_text.asm"
        include "../common/z80_matrix.asm"
read_line equ readline          ; keys_look isn't used
at_line equ readline
key_wanted equ HELD
KEYLINES equ LINES
