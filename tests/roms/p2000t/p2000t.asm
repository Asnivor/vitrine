; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Philips P2000T and P2000M: 4K in the monitor's place. It tests the RAM there is, with the
; banks at &E000, the screen's memory and the P2000M's attributes, looks at the cartridge, reads the mini cassette's lines,
; counts loops between two fields and in one of the CTC's timers, plays the one-bit sound, shows the teletext chip's colours,
; mosaics, flashing and tall letters (or the P2000M's attributes and all its characters), moves the picture sideways and
; doubles its columns; and then shows every key. With the drives fitted it reads a sector by the uPD765 and its interrupts,
; and waits for the board to say that the second drive is empty; with the CP/M board it goes over to that board's map, tests
; its memory there, and looks at its RAM disk.
        cpu z80
KEYS    equ $00                 ; a port a line; written, bit 0: 80 columns
CASSETTE equ $10                ; written: bit 6 the fields' interrupts, with all the keys at once on every line
LINES   equ $20                 ; read: the cassette's
SCROLL  equ $30
SOUND   equ $50
WIDTH   equ $70                 ; read on the P2000T
CTC     equ $88
FDC     equ $8C                 ; the uPD765's status, and after it its data
LATCH   equ $90                 ; bit 0 the data by DMA, 1 terminal count, 2 enabled, 3 the motors
BANK    equ $94
DISKBANK equ $95                ; the RAM disk's: bank, page, bytes
CPM     equ $20                 ; written, bit 7: the CP/M board's map
CART    equ $1000
SCREEN  equ $5000
ATTRIBUTES equ $5800
VARS    equ $6000
COLUMN  equ VARS+8
MONO    equ VARS+9              ; not 0: a P2000M
SLOW    equ VARS+10             ; the timer's interrupts
FINISHED equ VARS+11            ; the uPD765's interrupts
key_wanted equ VARS+32
BUFFER  equ $6900
AWAY    equ $8000               ; what runs in both maps: base RAM here, the first bank at $E000 in the other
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
        call disk
        call cpm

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
VECTORS: dw finished,slow_tick,tick,tick
tick:   push af
        push hl
        ld hl,TICKS
        inc (hl)
        pop hl
        pop af
        ei
        reti
finished:
        push af
        push hl
        ld hl,FINISHED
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

; The drives: the first one's track 1, sector 1, whose text is shown; then the second one, which is empty.
disk:   ld a,$04
        out (LATCH),a
        ex (sp),hl
        ex (sp),hl
        in a,(FDC)
        cp $80
        ret nz                  ; no board
        ld hl,t_disk
        call print
        xor a
        ld (FINISHED),a
        ld (SLOW),a
        ld a,$D7                ; channels 0 and 1 count one interrupt each time
        out (CTC),a
        ld a,1
        out (CTC),a
        ld a,$D7
        out (CTC+1),a
        ld a,1
        out (CTC+1),a
        ld a,$0C
        out (LATCH),a
        ld b,60
        call wait
        ld hl,commands
        call send               ; its times, with DMA
        call send               ; back to track 0
        ld b,1
        call done
        call send               ; how that went
        call result
        call result
        call send
        ld a,$0D
        out (LATCH),a
        ld hl,BUFFER
.byte:  in a,(LATCH)
        rrca
        jr nc,.byte
        in a,(FDC+1)
        ld (hl),a
        inc l
        jr nz,.byte
        ld a,$0F
        out (LATCH),a
        ld a,$0C
        out (LATCH),a
        ld b,2
        call done
        call result
        and $C0
        ld e,a
        ld b,6
.rest:  push bc
        call result
        pop bc
        djnz .rest
        push de
        ld hl,BUFFER
        ld b,8
.text:  ld a,(hl)
        inc hl
        push hl
        push bc
        call putc
        pop bc
        pop hl
        djnz .text
        ld a,' '
        call putc
        ld hl,BUFFER            ; its last byte makes the sum 0
        xor a
.sum:   add a,(hl)
        inc l
        jr nz,.sum
        pop de
        or e
        call verdict
        ld hl,t_empty
        call print
        ld hl,read_second
        call send
        ld b,50
        call wait
        xor a
        out (LATCH),a           ; it would go on looking for the disk
        ld a,(SLOW)
        dec a
        push af
        ld a,3
        out (CTC),a
        out (CTC+1),a
        pop af
        jp verdict

done:   ld a,(FINISHED)
        cp b
        jr nz,done
        ret
result: in a,(FDC)
        and $C0
        cp $C0
        jr nz,result
        in a,(FDC+1)
        ret
send:   ld b,(hl)
        inc hl
.byte:  in a,(FDC)
        and $C0
        cp $80
        jr nz,.byte
        ld a,(hl)
        out (FDC+1),a
        inc hl
        djnz .byte
        ret
commands: db 3,$03,$60,$34
        db 2,$07,1
        db 1,$08
        db 9,$46,1,1,0,1,1,1,$0E,$FF
read_second: db 9,$46,2,1,0,1,1,1,$0E,$FF

; The CP/M board: a program that stays at one address while the map under it changes.
cpm:    ld hl,away
        ld de,AWAY
        ld bc,away_end-away
        ldir
        xor a
        out (BANK),a
        ld hl,away
        ld de,BANKS             ; what the other map has at $8000
        ld bc,away_end-away
        ldir
        di
        call AWAY
        ei
        ld a,e
        inc a
        ret z                   ; no board
        push de
        ld hl,t_cpm
        call print
        pop de
        ld a,e
        or a
        call verdict
        ld a,$40                ; two pages of the RAM disk
        out (DISKBANK),a
        ld a,1
        out (DISKBANK+1),a
        ld b,0
.fill:  ld a,b
        out (DISKBANK+2),a
        djnz .fill
        ld a,2
        out (DISKBANK+1),a
        ld a,$99
        out (DISKBANK+2),a
        ld a,1
        out (DISKBANK+1),a
        in a,(DISKBANK+2)
        or a
        ret nz
        in a,(DISKBANK+2)
        inc a
        ret nz                  ; there is none
        ld hl,t_ramdisk
        call print
        ld a,2
        out (DISKBANK+1),a
        in a,(DISKBANK+2)
        sub $99
        jp verdict

; E: 0 all well, 1 a fault, $FF no board
away:   di
        ld a,$80
        out (CPM),a
        ld e,$FF
        ld a,($0001)            ; the monitor's second byte, or this program's
        cp $3E
        jr nz,.back
        inc e
        ld hl,$A000             ; the board's own 16K
.fill:  ld a,h
        xor l
        ld (hl),a
        inc hl
        ld a,h
        cp $E0
        jr nz,.fill
        ld h,$A0
.check: ld a,h
        xor l
        cp (hl)
        jr nz,.bad
        inc hl
        ld a,h
        cp $E0
        jr nz,.check
        ld a,($E000)            ; the cartridge's second 4K
        dec a
        jr nz,.bad
        ld a,'#'                ; the screen
        ld ($F7FF),a
        jr .back
.bad:   ld e,1
.back:  xor a
        out (CPM),a
        ret
away_end:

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
t_disk: db 13,"DISK ",0
t_empty: db ", EMPTY DRIVE ",0
t_cpm:  db 13,"CP/M BOARD ",0
t_ramdisk: db ", RAM DISK ",0
t_wide: db 13,"80 COLUMNS ",0
t_sound: db 13,"SOUND ",0
t_done: db "DONE",0
