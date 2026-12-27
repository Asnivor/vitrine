; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Primo: 16K, then the last 4K once more for the C-64, with a byte that says so. It tests the
; RAM and its second address, counts loops between two of the frame's interrupts in memory of the CPU's own and in the
; picture's, times the blanking, tries the serial bus and its interrupt, plays the speaker, shows both pages of the picture in
; one frame and, on the C-64, the colour adapter's elements and palettes; then every key, Reset and both joysticks.
        cpu z80
INPUT   equ $00                 ; bit 0 the key, 1 Reset, 5 blanking
OUTPUT  equ $00                 ; bit 2 the tape stopped, 3 the page, 4 the speaker, 6 the joysticks' clock, 7 the interrupt
BUSIN   equ $40
BUSOUT  equ $80
QUIET   equ $84
VARS    equ $4000
SERVED  equ VARS+8
SERIES  equ VARS+9              ; 0: an A, without a serial bus
ORIGIN  equ VARS+10             ; the picture's first page for text
key_wanted equ VARS+32
REPORT  equ $4040
STACK   equ $4800
SHARED  equ $C7F0
KEYLINES equ 11

        org $0000
        di
        im 1
        ld a,$04
        out (OUTPUT),a
        ld hl,$8000             ; 16K, 32K or 48K?
        ld (hl),$5A
        ld a,(hl)
        ld c,$40
        cp $5A
        jr nz,.sized
        ld a,$A5
        ld ($C000),a
        ld c,$80
        cp (hl)
        jr z,.sized
        ld c,$C0
.sized: ld a,c
        exx
        ld d,a
        exx
        ld d,$40
        ld ix,tested
        jp ram_test

        org $0038               ; the serial bus asks for service
        push af
        xor a
        out (BUSOUT),a
        ld a,1
        ld (SERVED),a
        pop af
        ei
        ret

        org $0066               ; a frame
        push hl
        push af
        ld hl,TICKS
        inc (hl)
        pop af
        pop hl
        retn

tested: ld sp,STACK
        ld a,e
        exx
        ld e,a
        push de                 ; pages, faults
        ld hl,REPORT
        ld (RPTR),hl
        ld a,$C8
        ld hl,COLOUR
        bit 0,(hl)
        jr z,.small
        ld a,$C7
.small: ld (ORIGIN),a
        ld a,$FF                ; what can be read back of the bus
        out (BUSOUT),a
        in a,(BUSIN)
        ld b,a
        xor a
        out (BUSOUT),a
        in a,(BUSIN)
        xor b
        and $3A
        ld (SERIES),a
        ld hl,plate_keys
        jr z,.keys
        ld hl,b_keys
.keys:  ld de,key_wanted
        ld bc,KEYLINES
        ldir
        ld a,(COLOUR)
        or a
        call nz,colours
        ld a,QUIET
        out (OUTPUT),a

        ld hl,t_title
        call print
        pop de
        push de
        ld a,d
        call hex
        ld hl,t_pages
        call print
        pop de
        ld a,e
        or a
        call verdict
        ld hl,t_twice           ; the last 16K is at $C000 too
        call print
        ld a,d
        ld h,a                  ; its first page: $40 to $C0
        ld l,$F1
        ld (hl),$3C
        ld a,($C0F1)
        cp $3C
        ld (hl),0
        call verdict
        ld hl,t_loops
        call print
        call count_loops
        ld hl,t_shared
        call print
        call count_shared
        ld hl,t_blank
        call print
        call count_blank
        ld hl,t_bus
        call print
        ld a,(SERIES)
        or a
        jr nz,.has
        ld hl,t_none
        call print
        jr .sound
.has:   cp $3A
        call verdict
        ld hl,t_service
        call print
        ei
        ld a,4
        out (BUSOUT),a
        ld b,0
.wait:  djnz .wait
        di
        ld a,(SERVED)
        cp 1
        call verdict
.sound: ld hl,t_letters
        call print
        ld a,32
.letter: push af
        call putc
        pop af
        inc a
        cp 128
        jr nz,.letter

        ld c,20
.pitch: ld d,120
.click: ld a,d
        and 1
        rlca
        rlca
        rlca
        rlca
        or QUIET
        out (OUTPUT),a
        ld b,c
.hold:  djnz .hold
        dec d
        jr nz,.click
        ld a,c
        add a,30
        ld c,a
        cp 110
        jr nz,.pitch

        call pages
        ld a,(COLOUR)
        or a
        call nz,elements
        ld hl,21<<8
        ld (CURSOR),hl
        ld hl,t_done
        call print
.look:  call keys_look
        jr .look

; ---- time ----
count_shared:
        ld a,(TICKS)
        ld l,a
.sync:  ld a,(TICKS)
        cp l
        jr z,.sync
        ld l,a
        ld de,0
.loop:  inc de
        ld a,(SHARED)
        ld a,(TICKS)
        cp l
        jr z,.loop
        ex de,hl
        jp hex16

count_blank:
        ld a,(TICKS)
        ld l,a
.sync:  ld a,(TICKS)
        cp l
        jr z,.sync
        ld hl,0
.loop:  inc hl
        in a,(INPUT)
        and $20
        jr nz,.loop
        jp hex16

; ---- both pages ----
; The upper half of the picture from one, the lower half from the other, for a while
pages:  ld hl,$E000
        ld de,$E001
        ld (hl),$F0
        ld bc,32
        ldir
        ld bc,$1F00-1-32
        ld a,$F0                ; steps down the page
        ld hl,$E020
.fill:  ld (hl),a
        inc hl
        ld d,a
        ld a,l
        and 31
        ld a,d
        jr nz,.same
        rrca
.same:  dec bc
        ld d,a
        ld a,b
        or c
        ld a,d
        jr nz,.fill
        ld a,(COLOUR)           ; the C-64's colours are in every page
        or a
        jr z,.go
        ld hl,$C000
        ld de,$E000
        ld bc,$0700
        ldir
.go:    ld b,25
.frame: push bc
        halt
        ld bc,1100              ; to the middle: some 28500 cycles
.wait:  dec bc
        ld a,b
        or c
        jr nz,.wait
        ld a,QUIET|8
        out (OUTPUT),a
        halt
        ld a,QUIET
        out (OUTPUT),a
        pop bc
        djnz .frame
        ret

; ---- the colour adapter ----
; Colours are three bits of red, three of green and two of blue, low when they shine. The first row says how large the elements
; are and which palettes take turns; three rows are the palettes, and those below hold each element's colour of 16.
colours:
        ld hl,$C000
        ld de,$C001
        ld bc,$06FF
        ld (hl),0
        ldir
        ld hl,palette
        ld de,$C020
        ld bc,96
        ldir
        ld hl,$C0C0+12*32       ; the rows of the letters and signs: in colours
        ld b,6
.rows:  ld c,16
        ld a,$01
.pair:  ld (hl),a
        inc hl
        ld (hl),a
        inc hl
        add a,$11
        dec c
        jr nz,.pair
        djnz .rows
        ld hl,$C002             ; each palette's frames
        ld (hl),20
        ld l,4
        ld (hl),20
        inc l
        ld (hl),20
        ld a,$84                ; the first alone
        ld ($C001),a
        ret

elements:
        ld a,$87                ; all three in turn
        ld ($C001),a
        ld b,2
        call wait
        ld a,$07
        ld ($C001),a
        ld b,100
        call wait
        ld a,2                  ; 6 by 6
        ld ($C000),a
        ld b,25
        call wait
        ld a,6                  ; 6 by 9
        ld ($C000),a
        ld b,25
        call wait
        xor a
        ld ($C000),a
        ld a,$84
        ld ($C001),a
        ld b,2
        call wait
        ld a,$04
        ld ($C001),a
        ret

; ---- text ----
putscr: push hl
        push de
        push bc
        cp 13
        jr z,.new
        ld l,a
        ld h,0
        add hl,hl
        add hl,hl
        add hl,hl
        ld de,letters-256
        add hl,de
        ld bc,(CURSOR)
        ld a,(ORIGIN)
        add a,b
        ld d,a
        ld e,c
        ld b,8
.line:  ld a,(hl)
        ld (de),a
        inc hl
        ld a,e
        add a,32
        ld e,a
        djnz .line
        ld hl,(CURSOR)
        inc l
        ld a,l
        cp 32
        jr nz,.done
.new:   ld hl,(CURSOR)
        ld l,0
        inc h
.done:  ld (CURSOR),hl
        pop bc
        pop de
        pop hl
        ret

; ---- keys ----
read_line:
        ld a,c
        cp 8
        jr z,.reset
        jr nc,.stick
        push bc
        push de
        rlca
        rlca
        rlca
        add a,7
        ld c,a
        ld b,8
        ld e,0
.key:   in a,(c)
        rrca
        rl e
        dec c
        djnz .key
        ld a,e
        pop de
        pop bc
        ret
.reset: in a,(INPUT)
        and 2
        rrca
        ret
.stick: ld a,(SERIES)           ; a contact at each of the clock's pulses
        or a
        ret z
        push bc
        push de
        push hl
        ld b,130                ; the counter goes back to 0
.rest:  djnz .rest
        ld d,1
        ld a,c
        cp 9
        jr z,.first
        ld d,4
.first: ld e,0
        ld hl,$0105
.contact:
        in a,(BUSIN)
        and d
        jr nz,.open
        ld a,e
        or h
        ld e,a
.open:  sla h
        ld a,QUIET|$40
        out (OUTPUT),a
        ld a,QUIET
        out (OUTPUT),a
        dec l
        jr nz,.contact
        ld a,e
        pop hl
        pop de
        pop bc
        ret

at_line:                        ; three to a row
        push hl
        ld a,c
        ld h,15
        cp KEYLINES
        jr nz,.find
        ld h,20
        ld l,0
        jr .there
.find:  ld l,0
.row:   cp 3
        jr c,.column
        sub 3
        inc h
        jr .row
.column:
        or a
        jr z,.there
        ld l,11
        dec a
        jr z,.there
        ld l,22
.there: ld (CURSOR),hl
        pop hl
        ret

t_title: db "TEST ROM - PRIMO",13,"RAM ",0
t_pages: db " PAGES ",0
t_twice: db ", TWICE ",0
t_loops: db 13,"LOOPS ",0
t_shared: db ", SHARED ",0
t_blank: db 13,"BLANK ",0
t_bus:  db 13,"BUS ",0
t_none: db "NONE",0
t_service: db ", SERVICE ",0
t_letters: db 13,13,0
t_done: db "DONE",0

plate_keys: db $FF,$FF,$D5,$FF,$FF,$FF,$BF,$FE,$00,$00,$00
b_keys:     db $FF,$FF,$FF,$FF,$FF,$FF,$BF,$FE,$00,$1F,$1F

; Behind and in front, 16 colours each; black, and white on blue
palette:
        db $FC,$FF,$FC,$1F,$1C,$E3,$E0,$03, $00,$92,$49,$B6,$DB,$24,$6D,$FC
        db $00,$1F,$E3,$FF,$03,$1C,$E0,$FC, $FF,$24,$6D,$49,$92,$DB,$B6,$00
        db $E3,$FF,$E3,$1F,$1C,$FC,$E0,$03, $00,$92,$49,$B6,$DB,$24,$6D,$E3
        db $00,$1F,$E3,$FF,$03,$1C,$E0,$FC, $FF,$24,$6D,$49,$92,$DB,$B6,$00
        db $1F,$FF,$1F,$1F,$1C,$FC,$E0,$03, $00,$92,$49,$B6,$DB,$24,$6D,$1F
        db $00,$1F,$E3,$FF,$03,$1C,$E0,$FC, $FF,$24,$6D,$49,$92,$DB,$B6,$00

        include "../common/z80_ram_test.asm"
        include "../common/z80_report.asm"
        include "../common/z80_wait.asm"

        org $3000
letters: font 8
signs:  db $18,$3C,$7E,$FF,$18,$18,$18,$18, $AA,$55,$AA,$55,$AA,$55,$AA,$55
        ds 30*8,$3C
COLOUR: db 0
        ds $0FFF-(COLOUR-letters),$FF
        font 8                  ; the C-64's
        db $18,$3C,$7E,$FF,$18,$18,$18,$18, $AA,$55,$AA,$55,$AA,$55,$AA,$55
        ds 30*8,$3C
        db 1
        ds $0FFF-(COLOUR-letters),$FF
