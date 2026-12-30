; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; What stands in for the Socrates' own ROM, 32K. It tests all four banks of the RAM through both windows, the ROM's banks and
; a cartridge, counts loops in a picture, tells whether the beam's two bits change, plays both voices, and shows the codes
; that the keyboard sends. A copy of the text is at 7E00h of the RAM. Below the text are the sixteen colours, whose upper
; eight change from line to line.
        cpu z80
ROMBANK equ $00
RAMBANK equ $08
VOICE1  equ $10
VOICE2  equ $11
LOUD1   equ $12
LOUD2   equ $13
TOPLOW  equ $20
TOPHIGH equ $21
KEYOFF  equ $30
BEAM    equ $40
KEYHIGH equ $50
KEYLOW  equ $51
; the RAM's bank 0 is the picture at 8000h, bank 3 has the colours; bank 1 at C000h the variables
DOTS    equ $8000
VARS    equ $FF00
COLUMN  equ VARS
ROW     equ VARS+1
COPY    equ VARS+2
TICKS   equ VARS+4
SEEN    equ VARS+5
STACK   equ $FE00
TEXT    equ $FE00               ; 7E00h of the RAM

        org 0
        di
        im 1
        jp start

        org $38
        push af
        ld a,(TICKS)
        inc a
        ld (TICKS),a
        pop af
        ei
        ret

start:  xor a
        out (LOUD1),a
        out (LOUD2),a
        out (RAMBANK),a         ; banks 0 and 0
        ld a,4                  ; 0 and 1
        out (RAMBANK),a
        ld d,$80
        ld c,$80
        ld ix,.low
        jp ram_test
.low:   ld a,e
        or a
        jr nz,.bad
        ld a,14                 ; 2 and 3
        out (RAMBANK),a
        ld d,$80
        ld c,$80
        ld ix,.high
        jp ram_test
.high:  ld a,e
        or a
        jr nz,.bad
; each bank's first byte gets its number through the first window, and is read through the second
        ld b,4
.mark:  ld a,b
        dec a
        out (RAMBANK),a
        ld ($8000),a
        djnz .mark
        ld b,4
.look:  ld a,b
        dec a
        rlca
        rlca
        out (RAMBANK),a
        ld a,b
        dec a
        ld hl,$C000
        cp (hl)
        jr nz,.bad
        djnz .look
        ld d,0
        jr .tested
.bad:   ld d,1
.tested:
        ld a,4+3                ; the colours: a rainbow in each of the eight tables
        out (RAMBANK),a
        ld hl,$B800
        ld c,0
.table: ld b,0
.shade: ld a,l
        rlca
        rlca
        and $F0
        or c
        add a,8
        ld (hl),a
        inc hl
        djnz .shade
        inc c
        ld a,c
        cp 8
        jr nz,.table
        ld a,4                  ; the picture and the variables
        out (RAMBANK),a
        ld sp,STACK
        push de
        ld hl,DOTS
        ld de,DOTS+1
        ld bc,$3FFF
        ld (hl),0
        ldir
        xor a
        ld (COLUMN),a
        ld (ROW),a
        ld (TICKS),a
        ld (SEEN),a
        out (TOPLOW),a
        out (TOPHIGH),a
        ld hl,TEXT
        ld (COPY),hl
        ld hl,t_title
        call print
        pop de
        ld a,d
        call verdict
        ld hl,t_rom
        call print
        ld a,1
        out (ROMBANK),a
        ld a,($4000)
        call hex
        ld hl,t_cart
        call print
        ld a,16
        out (ROMBANK),a
        ld a,($4000)
        call hex
        ld a,17
        out (ROMBANK),a
        ld a,($7FFF)
        call hex

        ld hl,t_loops
        call print
        ei
        halt
        ld hl,0
        ld a,(TICKS)
        ld c,a
.count: inc hl
        ld a,(TICKS)
        cp c
        jr z,.count
        call hexword

        ld hl,t_beam
        call print
        ld bc,0
        ld de,$30FF             ; D: the bits that were ever low, E: ever high
        ld hl,$00FF
.watch: in a,(BEAM)
        ld e,a
        or h
        ld h,a
        ld a,e
        and l
        ld l,a
        djnz .watch
        dec c
        jr nz,.watch
        ld a,h
        and $30
        ld e,a
        ld a,l
        and $30
        add a,e
        call hex

        ld a,200                ; the voices
        out (VOICE1),a
        ld a,150
        out (VOICE2),a
        ld a,$1A
        out (LOUD1),a
        ld a,$16
        out (LOUD2),a

        ld hl,DOTS+128*96       ; the colours, sixteen dots each
        ld c,16
.lines: ld d,0
.block: ld b,8
        ld a,d
        rlca
        rlca
        rlca
        rlca
        or d
.fill:  ld (hl),a
        inc hl
        djnz .fill
        inc d
        ld a,d
        cp 16
        jr nz,.block
        dec c
        jr nz,.lines

        ld hl,t_keys
        call print
        out (KEYOFF),a
        out (KEYHIGH),a
keys:   halt
        xor a                   ; the tones have been heard after half a second
        ld a,(TICKS)
        cp 60
        jr c,.sounds
        xor a
        out (LOUD1),a
        out (LOUD2),a
.sounds:
        in a,(KEYLOW)
        bit 7,a
        jr z,keys
        ld c,a
        in a,(KEYHIGH)
        ld b,a
        out (KEYHIGH),a
        ld a,c
        and $0F
        or b
        jr z,keys               ; nothing is held
        ld a,(SEEN)
        cp 20
        jr z,keys
        inc a
        ld (SEEN),a
        ld h,b
        ld l,c
        call hexword
        ld a,' '
        call putc
        jr keys

; A at the cursor and in the copy; 10 is a new line
putc:   push bc
        push de
        push hl
        cp 10
        jr z,.next
        push af
        ld hl,(COPY)
        ld (hl),a
        inc hl
        ld (COPY),hl
        sub 32
        ld l,a
        ld h,0
        add hl,hl
        add hl,hl
        add hl,hl
        ld de,letters
        add hl,de
        push hl
        ld a,(ROW)              ; 1280 bytes a row
        ld h,a
        add a,a
        add a,a
        add a,h
        add a,$80
        ld h,a
        ld a,(COLUMN)
        add a,a
        add a,a
        ld l,a
        pop de
        ld c,8
.line:  ld a,(de)
        inc de
        push de
        push hl
        ld b,4
.pair:  rlca
        ld d,0
        jr nc,.left
        ld d,$07
.left:  rlca
        jr nc,.right
        set 4,d
        set 5,d
        set 6,d
.right: ld (hl),d
        inc hl
        djnz .pair
        pop hl
        ld de,128
        add hl,de
        pop de
        dec c
        jr nz,.line
        ld a,(COLUMN)
        inc a
        ld (COLUMN),a
        cp 32
        jr c,.done
        pop af
        push af
.wrap:  xor a
        ld (COLUMN),a
        ld hl,ROW
        inc (hl)
.done:  pop af
        pop hl
        pop de
        pop bc
        ret
.next:  push af
        ld hl,(COPY)
        ld (hl),' '
        inc hl
        ld (COPY),hl
        jr .wrap

t_title: db "SOCRATES TEST",10,"RAM ",0
t_rom:  db 10,"ROM ",0
t_cart: db 10,"CARTRIDGE ",0
t_loops: db 10,"LOOPS ",0
t_beam: db 10,"BEAM ",0
t_keys: db 10,"KEYS ",0
        include "../common/z80_ram_test.asm"
        include "../common/z80_print.asm"
letters:
        include "../common/font.asm"

        org $4000
        db $5A
