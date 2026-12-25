; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROMs for the Samsung SPC-1500, in one file: the IPL ROM, the BASIC ROM (32K each), the characters
; and the three parts of the Korean ones (8K each). It draws what it finds:
;   the RAM, all 64K, and what can stand over its lower half; the picture's 58K, singly and three planes at once
;   colours, a palette, the priority, defined characters, Korean ones, 40 and 80 columns, rows of 8 and 16 lines
;   the AY-3-8910's registers, and its tones, noise and envelope
;   how often a loop goes round between two field interrupts, the switches, the keyboard and the joystick
        cpu z80
VARS    equ $F000
REPORT  equ $F100
STACK   equ $EFF0
KEYLINES equ 11                 ; the joystick is the last
AYPORTS equ $80                 ; port A in, B out
FIELD   equ 1                   ; ticks
COLUMNS equ VARS+32             ; bytes a line
TALL    equ VARS+33             ; 1: rows of 16 lines
STUB    equ $C000               ; where what turns the ROM off runs

PALETTE equ $1000
PRIORITY equ $1300
PATTERNS equ $1500              ; blue, red, green
CRTCREG equ $1800
CRTCDATA equ $1801
KEYS    equ $1900
PPIB    equ $1A01
PPIC    equ $1A02
PPICTRL equ $1A03
AYDATA  equ $1B00
AYREG   equ $1C00
TOROM   equ $1D00
TORAM   equ $1E00
ATTRS   equ $2000
CHARS   equ $3000
PLANES  equ $4000

        org $0000
        di
        im 1
        jp start

        org $0038
        include "../common/z80_tick.asm"

start:
        ld d,$80                ; the upper half is always RAM
        ld c,$80
        ld ix,.upper
        jp ram_test
.upper: ld a,e
        ld sp,STACK
        push af
        ld hl,low_test
        ld de,STUB
        ld bc,low_test_end-low_test
        ldir
        call STUB
        pop af
        sla e
        or e                    ; bit 0: a fault above $8000, bit 1: below
        ld (FAULTS),a
        ld hl,REPORT
        ld (RPTR),hl

        ld bc,PPICTRL
        ld a,$82                ; A and C out, B in
        out (c),a
        ld a,$84                ; the printer's strobe up, 40 columns
        ld bc,PPIC
        out (c),a

; ---- the picture's memory ----
        ld d,ATTRS/256
        ld e,8
        call port_test
        push af
        ld d,CHARS/256
        ld e,8
        call port_test
        push af
        ld d,PLANES/256
        ld e,$C0
        call port_test
        push af

; ---- the 6845: 262 lines of 912 dots, or 448 of 944 with the switch for 400 lines ----
        ld a,40
        ld (COLUMNS),a
        ld hl,crtc_40
        call is_fine
        jr z,.start
        ld a,1
        ld (TALL),a
        ld hl,crtc_40_fine
.start: call crtc
        ei

; ---- pictures: characters in every attribute, over three planes of the addresses' bits ----
        ld bc,ATTRS
.cells: ld a,c
        rlca
        rlca
        rlca
        and 7                   ; the colour
        bit 0,c
        jr z,.plain
        or 8                    ; inverse
.plain: bit 1,c
        jr z,.first
        or $40                  ; the second set
.first: out (c),a
        set 4,b
        ld a,c
        and $7F
        out (c),a
        res 4,b
        inc c
        jr nz,.cells
        inc b
        bit 2,b
        jr z,.cells
        ld bc,PLANES
.dots:  ld a,b
        rrca
        rrca
        rrca
        xor c
        out (c),a
        inc c
        jr nz,.dots
        inc b
        jr nz,.dots
        ld b,4
        call wait
        ld hl,palette_turned
        call palette
        ld a,$AA                ; the graphics' odd colours before the characters
        ld bc,PRIORITY
        out (c),a
        ld b,4
        call wait
        xor a
        ld bc,PRIORITY
        out (c),a
        ld hl,palette_plain
        call palette

; ---- characters of the program's own, in three colours ----
        call clear
        ld a,$20
        ld bc,ATTRS+$7FF        ; which one is written: that of a cell past the screen's end
        out (c),a
        ld hl,font
        ld e,32
.define: ld a,e
        ld bc,CHARS+$7FF
        out (c),a
        ld d,8
.row:   ld bc,PATTERNS
        ld a,(hl)
        out (c),a
        inc b
        and $F0
        out (c),a
        inc b
        ld a,(hl)
        and $0F
        out (c),a
        inc hl
        dec d
        jr nz,.row
        inc e
        ld a,e
        cp 96
        jr nz,.define
        ld bc,PATTERNS          ; and is read back: the last letter's rows
        ld hl,font+63*8
        ld d,8
        ld e,0
.read:  in a,(c)
        cp (hl)
        jr z,.same
        ld e,1
.same:  inc hl
        dec d
        jr nz,.read
        push de
        ld bc,ATTRS
.own:   ld a,c
        and 7
        or $20
        out (c),a
        set 4,b
        ld a,c
        and $3F
        add a,32
        out (c),a
        res 4,b
        inc c
        jr nz,.own
        ld b,4
        call wait

; ---- Korean characters: two bytes each, in rows of 16 lines ----
        ld a,(TALL)
        or a
        ld hl,crtc_40_tall
        call z,crtc
        ld bc,CHARS
.korean: ld a,c
        bit 0,c
        jr nz,.second
        rrca
        or $80
.second: out (c),a
        res 4,b
        ld a,c
        rrca
        rrca
        rrca
        rrca
        and $0F                 ; colours, and inverse
        jr nz,.colour
        ld a,7
.colour: out (c),a
        set 4,b
        inc c
        jr nz,.korean
        ld b,4
        call wait

; ---- 80 columns ----
        call clear
        ld hl,crtc_80
        ld a,(TALL)
        or a
        jr z,.wide
        ld hl,crtc_80_fine
.wide:  ld bc,PPIC
        ld a,$80
        out (c),a
        call crtc
        ld a,80
        ld (COLUMNS),a
        ld hl,CHARS
        ld (CURSOR),hl
        ld hl,t_wide
        call print
        ld b,4
        call wait

; ---- the results, in as many columns as the switch says ----
        call clear
        ld bc,PPIB
        in a,(c)
        and $10
        jr nz,.keep
        ld bc,PPIC
        ld a,$84
        out (c),a
        ld a,40
        ld (COLUMNS),a
        ld hl,crtc_40
        ld a,(TALL)
        or a
        jr z,.set
        ld hl,crtc_40_fine
.set:   call crtc
.keep:  ld hl,CHARS
        ld (CURSOR),hl
        ld hl,t_title
        call print
        ld hl,t_ram
        call print
        ld a,(FAULTS)
        or a
        call verdict
        ld hl,t_basic
        call print
        call basic_rom
        call verdict
        ld hl,t_own
        call print
        pop de
        ld a,e
        or a
        call verdict
        ld hl,t_planes
        call print
        pop af
        call verdict
        ld hl,t_chars
        call print
        pop af
        call verdict
        ld hl,t_attrs
        call print
        pop af
        call verdict
        ld hl,t_together
        call print
        call planes_together
        call verdict
        ld hl,t_ay
        call print
        call ay_check
        call verdict
        ld hl,t_loops
        call print
        call count_loops
        ld hl,t_switches
        call print
        ld hl,t_80
        ld a,(COLUMNS)
        cp 80
        jr z,.eighty
        ld hl,t_40
.eighty: call print
        call is_fine
        ld hl,t_200
        jr z,.coarse
        ld hl,t_400
.coarse: call print
        ld e,14
        call ay_read
        and $10
        ld hl,t_english
        jr z,.english
        ld hl,t_korean
.english: call print
        ld hl,ay_song
        call ay_play
keys:   halt
        call keys_look
        jr keys

is_fine:                        ; NZ: the switch for 400 lines
        ld e,14
        call ay_read
        and $80
        ret

; Three planes at once: raising port C's bit 5 starts it, and a read ends it.
planes_together:                ; Z: good
        di
        ld bc,PPICTRL
        ld a,$0A
        out (c),a
        inc a
        out (c),a
        ld a,$C3
        ld bc,$1234             ; all three
        out (c),a
        ld a,$3C
        ld bc,$5235             ; but the first
        out (c),a
        ld bc,$1000
        in a,(c)
        ld bc,PPICTRL
        ld a,$0A
        out (c),a
        ei
        ld hl,.cells
        ld d,6
.next:  ld c,(hl)
        inc hl
        ld b,(hl)
        inc hl
        in a,(c)
        cp (hl)
        ret nz
        xor a
        out (c),a
        inc hl
        dec d
        jr nz,.next
        ret
.cells: db $34,$52,$C3, $34,$92,$C3, $34,$D2,$C3, $35,$52,$00, $35,$92,$3C, $35,$D2,$3C

clear:  ld bc,ATTRS
.cell:  ld a,7
        out (c),a
        set 4,b
        ld a,32
        out (c),a
        res 4,b
        inc c
        jr nz,.cell
        inc b
        bit 3,b
        jr z,.cell
        ld bc,PLANES
        xor a
.dots:  out (c),a
        inc c
        jr nz,.dots
        inc b
        jr nz,.dots
        ret

palette:                        ; three bytes at HL
        ld bc,PALETTE
        ld e,3
.next:  ld a,(hl)
        inc hl
        out (c),a
        inc b
        dec e
        jr nz,.next
        ret
palette_plain: db $AA,$CC,$F0
palette_turned: db $CC,$F0,$AA

crtc:   ld d,0                  ; registers 0 to 13 from HL
.next:  ld bc,CRTCREG
        out (c),d
        inc c
        ld a,(hl)
        inc hl
        out (c),a
        inc d
        ld a,d
        cp 14
        jr nz,.next
        ret
crtc_40:      db 56,40,48,$34, 31,6,25,28, 0,7,$20,0, 0,0
crtc_80:      db 113,80,93,$38, 31,6,25,28, 0,7,$20,0, 0,0
crtc_40_tall: db 56,40,48,$34, 15,6,12,14, 0,15,$20,0, 0,0
crtc_40_fine: db 58,40,50,$34, 27,0,25,26, 0,15,$20,0, 0,0
crtc_80_fine: db 117,80,97,$38, 27,0,25,26, 0,15,$20,0, 0,0

; The BASIC ROM comes in with a nought in bit 1 of the AY's port B.
basic_rom:                      ; Z: good
        di
        ld hl,read_basic
        ld de,STUB
        ld bc,read_basic_end-read_basic
        ldir
        call STUB
        ei
        ld hl,STUB+$100
        ld de,basic_text_copy
        ld b,8
.next:  ld a,(de)
        cp (hl)
        ret nz
        inc hl
        inc de
        djnz .next
        ret
basic_text_copy: db "OTHERROM"

; what runs in the RAM at STUB
read_basic:
        ld bc,AYREG
        ld a,15
        out (c),a
        dec b                   ; AYDATA
        xor a
        out (c),a
        ld hl,$0000
        ld de,STUB+$100
        ld bc,8
        ldir
        ld bc,AYDATA
        ld a,2
        out (c),a
        ret
read_basic_end:

low_test:
        ld bc,TORAM
        out (c),a
        ld d,$00
        ld c,$80
        ld ix,STUB+low_back-low_test
        include "../common/z80_ram_test.asm"
low_back:
        ld bc,TOROM
        out (c),a
        ret
low_test_end:

; ---- what the common parts want ----
putscr: push hl
        push bc
        ld bc,(CURSOR)
        cp 13
        jr z,.line
        out (c),a
        inc bc
.done:  ld (CURSOR),bc
        pop bc
        pop hl
        ret
.line:  push de
        ld hl,CHARS
        ld a,(COLUMNS)
        ld e,a
        ld d,0
.next:  add hl,de               ; the first line past the cursor
        ld a,l
        sub c
        ld a,h
        sbc a,b
        jr c,.next
        ld a,l
        cp c
        jr z,.next
        ld b,h
        ld c,l
        pop de
        jr .done

at_line:                        ; from line 16 on, two a line
        push bc
        ld hl,CHARS
        ld a,(COLUMNS)
        ld e,a
        ld d,0
        ld a,c
        srl a
        add a,16
        ld b,a
.down:  add hl,de
        djnz .down
        bit 0,c
        jr z,.left
        ld de,20
        add hl,de
.left:  ld (CURSOR),hl
        pop bc
        ret

read_line:
        push bc
        ld a,c
        cp 10
        jr z,.stick
        ld b,KEYS/256
        in a,(c)
        jr .down
.stick: push de
        ld e,14
        call ay_read
        pop de
        or $90
.down:  cpl
        pop bc
        ret

ay_write:
        push bc
        ld bc,AYREG
        out (c),e
        dec b
        out (c),a
        pop bc
        ret
ay_read:
        push bc
        ld bc,AYREG
        out (c),e
        dec b
        in a,(c)
        pop bc
        ret

        include "../common/z80_port_test.asm"
        include "../common/z80_report.asm"
        include "../common/z80_wait.asm"
        include "../common/z80_ay.asm"

key_wanted: db $76,$FF,$FF,$FF,$FF,$F2,$FE,$FA,$FA,$FF,$6F

t_title: db "VITRINE TEST ROM - SPC-1500",13,0
t_ram:  db "RAM 64K ",0
t_basic: db 13,"SECOND ROM ",0
t_own:  db 13,"DEFINED CHARACTERS ",0
t_planes: db 13,"PLANES 48K ",0
t_chars: db 13,"CHARACTERS ",0
t_attrs: db 13,"ATTRIBUTES ",0
t_together: db 13,"PLANES TOGETHER ",0
t_ay:   db 13,"AY REGISTERS ",0
t_loops: db 13,"LOOPS A FIELD ",0
t_switches: db 13,"SWITCHES: ",0
t_40:   db "40 COLUMNS, ",0
t_80:   db "80 COLUMNS, ",0
t_200:  db "200 LINES, ",0
t_400:  db "400 LINES, ",0
t_english: db "ENGLISH",0
t_korean: db "KOREAN",0
t_wide: db "EIGHTY COLUMNS: 0123456789 0123456789 0123456789 0123456789 0123456789 012345678",0

        include "../common/font.asm"

        org $8000               ; the BASIC ROM: something else than the first
        db "OTHERROM"

; The fonts have ones for the paper. The first has a set in rows of 8 lines, a second (upside down in its colours, to
; tell them apart), and one of 16 lines.
        org $10000
        ds 32*16,$FF
        font 16, inverse
        ds 32*16,$FF
        ds 32*16
        font 16
        ds 32*16
        ds 32*16,$FF
        font 16, inverse, tall
        ds $12000-$,$FF
; Korean: 32 letters of 32 bytes in each set, here our letters in four ways, so that a wrong letter or set shows.
        font 32, inverse, tall
        font 32, inverse, tall, mirror
        font 32, inverse
        font 32, inverse, mirror
        font 32, inverse
        font 32, inverse, tall
        font 32, inverse, mirror
        font 32, inverse, tall, mirror
        font 32, inverse, mirror
        font 32, inverse, tall, mirror
        font 32, inverse, tall
        font 32, inverse
