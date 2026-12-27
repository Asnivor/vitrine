; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Philips P2000T and P2000M: 4K in the monitor's place. It tests the RAM there is, with the
; banks at &E000, the screen's memory and the P2000M's attributes, looks at the cartridge, reads the mini cassette's lines,
; counts loops between two fields and in one of the CTC's timers, plays the one-bit sound, shows the teletext chip's colours,
; mosaics, flashing and tall letters (or the P2000M's attributes and all its characters), moves the picture sideways and
; doubles its columns; and then shows every key.
        cpu z80
KEYS    equ $00                 ; a port a line; written, bit 0: 80 columns
CASSETTE equ $10                ; written: bit 6 the fields' interrupts, with all the keys at once on every line
LINES   equ $20                 ; read: the cassette's
SCROLL  equ $30
SOUND   equ $50
WIDTH   equ $70                 ; read on the P2000T
CTC     equ $88
BANK    equ $94
CART    equ $1000
SCREEN  equ $5000
ATTRIBUTES equ $5800
VARS    equ $6000
COLUMN  equ VARS+8
MONO    equ VARS+9              ; not 0: a P2000M
SLOW    equ VARS+10             ; the timer's interrupts
key_wanted equ VARS+32
REPORT  equ $6040
STACK   equ $6800
BANKS   equ $E000
KEYLINES equ 10

        org $0000
        di
        xor a
        out (CASSETTE),a
        ld hl,$A000             ; 16K or 32K, beside the banks
        ld (hl),$5A
        ld a,(hl)
        ld c,$40
        cp $5A
        jr nz,.sized
        ld c,$80
.sized: ld a,c
        exx
        ld d,a
        exx
        ld d,$60
        ld ix,.main
        jp ram_test
.main:  ld sp,STACK
        ld a,e
        exx
        ld e,a
        push de                 ; pages, faults
        ld d,SCREEN>>8
        ld c,8
        call test_ram
        push de
        ld hl,REPORT
        ld (RPTR),hl
        ld hl,wanted
        ld de,key_wanted
        ld bc,KEYLINES
        ldir
        in a,(WIDTH)
        and $80
        ld (MONO),a

        ld a,VECTORS>>8
        ld i,a
        im 2
        ld a,VECTORS&255
        out (CTC),a
        ld a,$D7                ; channel 3 counts the fields one by one
        out (CTC+3),a
        ld a,1
        out (CTC+3),a
        ld a,$40
        out (CASSETTE),a
        ld hl,SCREEN
        ld (CURSOR),hl
        ei

        ld hl,t_title
        call print
        pop bc
        pop de
        push bc
        ld a,d
        call hex
        ld hl,t_pages
        call print
        ld a,e
        or a
        call verdict
        call banks_test
        ld hl,t_screen
        call print
        pop de
        ld a,e
        or a
        call verdict
        ld a,(MONO)
        or a
        jr z,.colour
        ld hl,t_attributes
        call print
        ld d,ATTRIBUTES>>8
        ld c,8
        call test_ram
        ld a,e
        or a
        call verdict
.colour:
        ld hl,t_cart
        call print
        ld hl,CART
        ld b,0
        ld e,0
.cart:  ld a,(hl)               ; its first 256 bytes, and one more in each 4K, count up
        sub l
        or e
        ld e,a
        inc l
        djnz .cart
        ld a,($2000)
        dec a
        or e
        ld e,a
        ld a,($3000)
        sub 2
        or e
        ld e,a
        ld a,($4FFF)
        sub 3
        or e
        call verdict

        ld hl,t_lines
        call print
        in a,(LINES)
        call hex
        ld hl,t_loops
        call print
        call count_loops
        ld hl,t_timer           ; the clock by 256, by 200: some 49 a second, over 25 fields
        call print
        ld a,$B7
        out (CTC+1),a
        ld a,200
        out (CTC+1),a
        ld a,(TICKS)
        add a,25
        ld hl,TICKS
.fields: cp (hl)
        jr nz,.fields
        ld a,(SLOW)
        call hex
        ld a,3
        out (CTC+1),a

        ld a,(MONO)
        or a
        jr nz,.mono
        call teletext
        jr .shown
.mono:  call characters
.shown: ld hl,t_sound
        call print
        ld hl,tones
        ld e,5
.tone:  ld b,(hl)
        inc hl
        ld d,(hl)
        inc hl
        ld a,1
.half:  out (SOUND),a
        ld c,b
.hold:  nop
        dec c
        jr nz,.hold
        xor 1
        dec d
        jr nz,.half
        dec e
        jr nz,.tone
        ld hl,t_done
        call print
.look:  call keys_look
        jr .look

test_ram:                       ; as ram_test, with a stack
        ld ix,.back
        jp ram_test
.back:  ret

banks_test:
        ld hl,t_banks
        call print
        ld b,8                  ; each its number, the last one first
.mark:  ld a,b
        dec a
        out (BANK),a
        ld (BANKS+$1000),a
        djnz .mark
        ld c,0
.count: ld a,c
        out (BANK),a
        ld a,(BANKS+$1000)
        cp c
        jr nz,.counted
        inc c
        bit 3,c
        jr z,.count
.counted:
        ld a,c
        call hex
        ld a,' '
        call putc
        ld a,c
        or a
        ret z
        ld b,c
        ld e,0
.test:  ld a,b
        dec a
        out (BANK),a
        push bc
        push de
        ld d,BANKS>>8
        ld c,$20
        call test_ram
        ld a,e
        pop de
        or e
        ld e,a
        pop bc
        djnz .test
        ld a,e
        or a
        jp verdict

; The teletext chip: each colour's letters and mosaics, joined and apart; a coloured ground; flashing; the same characters
; inverted; tall ones. Then the picture's memory a character at a time, and 80 columns.
teletext:
        ld hl,SCREEN+10*80
        ld b,1
.colour: push hl
        ld (hl),b
        inc hl
        ld a,'A'
        ld c,4
.letter: ld (hl),a
        inc hl
        inc a
        dec c
        jr nz,.letter
        ld a,b
        add a,$10
        ld (hl),a
        inc hl
        ld a,$21
        ld c,8
.block: ld (hl),a
        inc hl
        add a,$0B
        or $20
        and $7F
        dec c
        jr nz,.block
        ld (hl),$1A             ; apart, on a ground of the colour
        inc hl
        ld (hl),$7F
        inc hl
        ld (hl),$19
        inc hl
        ld (hl),$7F
        inc hl
        ld (hl),$1D
        inc hl
        ld (hl),$08
        inc hl
        ld a,b
        xor 7
        ld (hl),a
        inc hl
        ld (hl),'X'
        inc hl
        ld (hl),$09
        inc hl
        ld (hl),'Y'
        inc hl
        ld (hl),$1C
        inc hl
        ld (hl),'Z'
        inc hl
        ld a,'A'+$80
        ld c,6
.other: ld (hl),a
        inc hl
        inc a
        dec c
        jr nz,.other
        pop hl
        ld de,80
        add hl,de
        inc b
        ld a,b
        cp 8
        jr nz,.colour
        ld hl,tall
        ld de,SCREEN+17*80
        ld bc,tall_end-tall
        ldir
        ld c,$18
.move:  ld a,c
        out (SCROLL),a
        ld b,3
        call wait
        dec c
        jp p,.move
        ld a,$80                ; no picture
        out (SCROLL),a
        ld b,4
        call wait
        ld a,1
        out (KEYS),a
        xor a
        out (SCROLL),a
        ld b,12
        call wait
        in a,(WIDTH)
        push af
        xor a
        out (KEYS),a
        in a,(WIDTH)
        ld b,a
        pop af
        sub b                   ; 1 and 0
        dec a
        push af
        ld hl,t_wide
        call print
        pop af
        jp verdict

; The P2000M: every character code in 80 columns, first plain, then with each of the attributes.
characters:
        ld hl,SCREEN+10*80
        ld de,ATTRIBUTES+10*80
        ld bc,$0200
        xor a
.one:   ld (hl),c
        ld (de),a
        inc hl
        inc de
        inc c
        jr nz,.one
        inc a
        djnz .one
        ld hl,SCREEN+17*80
        ld de,ATTRIBUTES+17*80
        ld c,0
.set:   ld a,c
        rrca
        rrca
        rrca
        and $0F
        ld (de),a
        ld a,c
        and 7
        add a,'S'
        ld (hl),a
        inc hl
        inc de
        inc c
        ld a,c
        cp 128
        jr nz,.set
        ld b,30
        jp wait

        org $0500
VECTORS: dw tick,slow_tick,tick,tick
tick:   push af
        push hl
        ld hl,TICKS
        inc (hl)
        pop hl
        pop af
        ei
        reti
slow_tick:
        push af
        push hl
        ld hl,SLOW
        inc (hl)
        pop hl
        pop af
        ei
        reti

putscr: push hl
        push de
        ld hl,(CURSOR)
        cp 13
        jr z,.new
        ld (hl),a
        inc hl
        ld a,(COLUMN)
        inc a
        jr .put
.new:   ld a,(COLUMN)
        ld e,a
        ld a,80
        sub e
        ld e,a
        ld d,0
        add hl,de
        xor a
.put:   ld (COLUMN),a
        ld (CURSOR),hl
        pop de
        pop hl
        ret

read_line:
        push de
        push bc
        di
        xor a
        out (CASSETTE),a
        in a,(c)
        cpl
        ld d,a
        ld a,$40
        out (CASSETTE),a
        ei
        ld a,d
        pop bc
        pop de
        ret

at_line:
        ld a,c                  ; four to a row
        and 3
        ld l,a
        add a,a
        add a,a
        add a,a
        add a,l
        ld l,a
        ld h,0
        ld de,SCREEN+20*80
        add hl,de
        ld a,c
        rrca
        rrca
        and 3
        ld de,80
        jr z,.done
.down:  add hl,de
        dec a
        jr nz,.down
.done:  ld (CURSOR),hl
        ret

        include ../common/z80_ram_test.asm
        include ../common/z80_report.asm
        include ../common/z80_wait.asm

wanted: db $FF,$FF,$FF,$FF,$FF,$FF,$FF,$FF,$FF,$81
tones:  db 200,60,150,80,100,120,60,200,30,250
tall:   db $0D,$03,"TALL",$0C,$06,"SMALL",$0D,$02,"TALL",$1E,$12,$7F,$11,$14,$7F,$1F
tall_end:

t_title: db "TEST ROM - PHILIPS P2000",13,0
t_pages: db " PAGES OF RAM ",0
t_banks: db ", BANKS ",0
t_screen: db 13,"SCREEN ",0
t_attributes: db ", ATTRIBUTES ",0
t_cart: db 13,"CARTRIDGE ",0
t_lines: db ", TAPE ",0
t_loops: db 13,"LOOPS A FIELD ",0
t_timer: db ", TIMER ",0
t_wide: db 13,"80 COLUMNS ",0
t_sound: db 13,"SOUND ",0
t_done: db "DONE",0
