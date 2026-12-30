; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Microbee, 4K for all five models. It tests the RAM, the screen's, the characters' and the
; colours' memory, the 128K's banks and what it can do with the screen's, looks at the ROMs beside it, at the disk
; controller and at the clock chip, counts loops between two interrupts, which come through the PIO from the picture's
; vertical sync or from the clock chip, plays the one-bit sound, shows every character and colour; and then every key,
; which the CRTC finds: each is an address, and its light pen input says whether the key there is down.
PIOA    equ $00
PIOB    equ $02                 ; bit 1 the tape, 6 the loudspeaker; read: 0 the tape, 7 the sync or the clock chip
PIOBC   equ $03
RTCAT   equ $04
RTCOUT  equ $06
RTCIN   equ $07
COLOUR  equ $08                 ; bits 1 to 3 the ground, 6 the colours' memory at &F800
PAK     equ $0A                 ; written: the ROM at &C000; read, by A8: the half of the one at &E000
LATCH   equ $0B                 ; the characters' ROM at &F000; the CRTC doesn't look at the keys then
CRTC    equ $0C
CRTCDATA equ $0D
MORE    equ $1C                 ; the 128K: bit 4 the attributes that it hasn't got
DISK    equ $44
DISKDRIVE equ $48
BANK    equ $50
SCREEN  equ $F000
OWN     equ $F800               ; the characters 128 to 255
VARS    equ $0100
COLUMN  equ VARS+8
COLOURS equ VARS+9              ; not 0: a model with colours
BIG     equ VARS+10             ; not 0: the 128K
key_wanted equ VARS+32
REPORT  equ VARS+$40
STACK   equ $1000
BELOW   equ $1000               ; a routine that must not be in the ROM
KEYLINES equ 8
MARK    equ $0018               ; in each bank of the 128K's lower half

start:  di
        ld d,0
        ld c,$80
        ld ix,.first
        jp ram_test
.first: ld a,e
        exx
        ld e,a                  ; E' the RAM's faults, B' how many banks, C' theirs
        ld bc,$0100
        exx
        ld a,$30
        out (MORE),a
        in a,(MORE)
        cp $30
        jr nz,.small
        xor a
        out (MORE),a
        exx
        ld b,4                  ; the lower half's banks, the last one first
.mark:  ld a,b
        dec a
        out (BANK),a
        ld (MARK),a
        djnz .mark
        ld b,0
.count: ld a,b
        out (BANK),a
        ld a,(MARK)
        cp b
        jr nz,.counted
        inc b
        bit 2,b
        jr z,.count
.counted:
        exx
        ld a,1                  ; test all but the first
.bank:  out (BANK),a
        exx
        ld d,a
        exx
        ld d,0
        ld c,$80
        ld ix,.tested
        jp ram_test
.tested: ld a,e
        exx
        or c
        ld c,a
        ld a,d
        inc a
        cp b
        exx
        jr c,.bank
        xor a
        out (BANK),a
.small: ld sp,STACK
        exx
        push bc
        push de
        exx
        ld hl,VARS
        ld b,$40
.clear: ld (hl),0
        inc hl
        djnz .clear
        ld hl,REPORT
        ld (RPTR),hl
        ld hl,SCREEN
        ld (CURSOR),hl
        ld hl,wanted
        ld de,key_wanted
        ld bc,KEYLINES
        ldir
        ld a,$4E
        out (COLOUR),a
        in a,(COLOUR)
        cp $4E
        jr nz,.plain
        ld a,1
        ld (COLOURS),a
.plain: ld a,$30
        out (MORE),a
        in a,(MORE)
        cp $30
        jr nz,.models
        ld a,1
        ld (BIG),a
        xor a
        out (MORE),a
.models:
        call crtc_start
        ld d,SCREEN>>8          ; the screen's memory, with the characters' and the colours'
        ld c,$08
        xor a
        out (COLOUR),a
        call test_ram
        push de
        ld d,OWN>>8
        ld c,$08
        call test_ram
        push de
        ld a,(COLOURS)
        or a
        ld e,0
        jr z,.grey
        ld a,$40
        out (COLOUR),a
        ld d,OWN>>8
        ld c,$08
        call test_ram
.grey:  push de
        call pictures
        call interrupts

        ld hl,t_title
        call print
        pop de
        pop hl
        ld d,l
        pop hl
        ld h,d
        pop bc                  ; the RAM's in C, the characters' H, the screen's L, the colours' E
        push bc
        push hl
        push de
        ld a,c
        or a
        call verdict
        ld hl,t_screen
        call print
        pop de
        pop hl
        ld a,l
        or h
        or e
        call verdict
        ld hl,t_banks
        call print
        pop de                  ; the banks and their faults
        pop bc
        ld a,b
        call hex
        ld a,' '
        call putc
        ld a,c
        or a
        call verdict
        ld a,(BIG)
        or a
        call nz,upper
        ld a,start>>8
        cp $80
        call z,roms
        ld hl,t_font
        call print
        di
        ld a,1
        out (LATCH),a
        ld hl,SCREEN
        ld bc,0
.sum:   ld a,b
        add a,(hl)
        rlca
        ld b,a
        inc hl
        bit 3,h
        jr z,.sum
        xor a
        out (LATCH),a
        ei
        ld a,b
        call hex
        ld hl,t_loops
        call print
        call count_loops
        ld a,(BIG)
        or a
        call nz,clock
        in a,(DISKDRIVE)
        cp $7F                  ; &FF without the board
        call z,disk
        call sound
        call second_font
        ld hl,t_done
        call print
.look:  call keys_look
        jr .look

test_ram:                       ; as ram_test, with a stack
        ld ix,.back
        jp ram_test
.back:  ret

; The 128K's upper half: a write to where the ROM is reaches the RAM's second bank; the picture's memory can move down to
; &8000; and without a premium board the screen's attributes keep nothing.
upper:  ld hl,t_upper
        call print
        ld hl,.code
        ld de,BELOW
        ld bc,.end-.code
        ldir
        di
        call BELOW
        ei
        or a
        jp verdict
.code:  ld a,$5A
        ld ($9018),a
        ld a,$04                ; no ROM
        out (BANK),a
        ld a,($9018)
        sub $5A
        ld d,a
        ld a,$10                ; the picture's memory below
        out (BANK),a
        ld hl,$8000+15*64
        ld (hl),'*'
        xor a
        out (BANK),a
        ld a,(SCREEN+15*64)
        sub '*'
        or d
        ld d,a
        ld a,$10
        out (MORE),a
        ld (SCREEN+15*64),a
        xor a
        out (MORE),a
        ld hl,SCREEN+15*64
        ld a,(hl)
        ld (hl),' '
        sub '*'
        or d
        ret
.end:

; What the ROMs beside this one begin with: at &9000, &A000 and &B000, three that share &C000, and the halves of the one at
; &E000.
roms:   ld a,(BIG)
        or a
        ret nz
        ld hl,t_roms
        call print
        ld hl,$9000
.next:  call .show
        ld a,h
        add a,$10
        ld h,a
        cp $C0
        jr nz,.next
        ld a,1
        out (PAK),a
        call .show
        ld a,5
        out (PAK),a
        call .show
        xor a
        out (PAK),a
        call .show
        ld h,$E0
        ld bc,$0100+PAK
        in a,(c)
        call .show
        ld b,0
        in a,(c)
.show:  ld a,(hl)
        call hex
        ld a,' '
        jp putc

; The clock chip: its RAM, and a second that passes.
clock:  ld hl,t_clock
        call print
        di
        ld a,$20
        out (RTCAT),a
        ld a,$A5
        out (RTCOUT),a
        ld a,$21
        out (RTCAT),a
        ld a,$5A
        out (RTCOUT),a
        in a,(RTCIN)
        sub $5A
        ld d,a
        ld a,$20
        out (RTCAT),a
        in a,(RTCIN)
        sub $A5
        or d
        ld d,a
        xor a
        out (RTCAT),a
        in a,(RTCIN)
        ld e,a
        ei
        ld b,80
        call wait
        di
        xor a
        out (RTCAT),a
        in a,(RTCIN)
        ei
        cp e
        jr nz,.runs
        ld d,1
.runs:  ld a,d
        or a
        jp verdict

disk:   ld hl,t_disk
        call print
        xor a
        out (DISKDRIVE),a
        ld c,DISK
        jp wd_test

sound:  ld hl,t_sound
        call print
        ld hl,tones
        ld e,5
.tone:  ld b,(hl)
        inc hl
        ld d,(hl)
        inc hl
        xor a
.half:  out (PIOB),a
        ld c,b
.hold:  nop
        dec c
        jr nz,.hold
        xor $40
        dec d
        jr nz,.half
        dec e
        jr nz,.tone
        xor a
        out (PIOB),a
        ret

; The other half of the characters' ROM, which part of the picture's address chooses, for a moment; and other grounds.
second_font:
        ld a,12
        ld e,$20
        call crtc_set
        ld a,(COLOURS)
        or a
        jr z,.wait
        ld b,8
.ground: ld a,b
        dec a
        add a,a
        out (COLOUR),a
        push bc
        ld b,4
        call wait
        pop bc
        djnz .ground
.wait:  ld b,8
        call wait
        ld a,12
        ld e,0
crtc_set:                       ; register A := E
        out (CRTC),a
        ld a,e
        out (CRTCDATA),a
        ret

; ---- the picture ----
; 64 characters of 16 lines in 16 rows; a line is 108 of the CRTC's characters, or 96 on the first model.
crtc_start:
        ld hl,crtc_table
        ld a,(COLOURS)
        ld c,a
        xor a
.next:  ld e,(hl)
        inc hl
        call .one
        inc a
        cp 16
        jr nz,.next
        ld a,c
        or a
        ret nz
        ld e,$5F
        xor a
.one:   push af
        call crtc_set
        pop af
        ret

; Rows 8 to 11: every character twice, those of our own turned over, each in a colour of its own.
pictures:
        ld hl,SCREEN
        ld de,SCREEN+1
        ld bc,$03FF
        ld (hl),' '
        ldir
        xor a
        out (COLOUR),a
        ld a,1                  ; the ROM's characters, all their dots the other way round
        out (LATCH),a
        ld hl,SCREEN
.copy:  ld a,(hl)
        cpl
        set 3,h
        ld (hl),a
        res 3,h
        inc hl
        bit 3,h
        jr z,.copy
        xor a
        out (LATCH),a
        ld hl,SCREEN+8*64
.show:  ld (hl),l
        inc l
        jr nz,.show
        ld a,(COLOURS)
        or a
        ret z
        ld a,$40
        out (COLOUR),a
        ld hl,OWN
        ld de,OWN+1
        ld bc,$03FF
        ld (hl),7
        ldir
        ld hl,OWN+8*64
.paint: ld (hl),l
        inc l
        jr nz,.paint
        xor a
        out (COLOUR),a
        ret

; ---- interrupts ----
interrupts:
        ld a,VECTOR>>8
        ld i,a
        im 2
        ld a,$CF                ; port B bit by bit: two outputs
        out (PIOBC),a
        ld a,$BD
        out (PIOBC),a
        ld a,VECTOR&255
        out (PIOBC),a
        ld a,$B7                ; as bit 7 goes up
        out (PIOBC),a
        ld a,$7F
        out (PIOBC),a
        ld a,(BIG)
        or a
        jr z,.ready
        ld a,10                 ; the clock chip runs, and asks 64 times a second
        ld e,$2A
        call rtc_set
        ld a,11
        ld e,$42
        call rtc_set
.ready: ei
        ret
rtc_set:
        out (RTCAT),a
        ld a,e
        out (RTCOUT),a
        ret
tick:   push af
        push hl
        ld hl,TICKS
        inc (hl)
        ld a,(BIG)
        or a
        jr z,.done
        ld a,12                 ; it is content once this is read
        out (RTCAT),a
        in a,(RTCIN)
.done:  pop hl
        pop af
        ei
        reti

; ---- the keys: address &000 to &3F0, by 16 ----
read_line:
        push bc
        push de
        push hl
        di
        ld a,1
        out (LATCH),a
        ld h,0                  ; the line's first key
        ld a,c
        rrca
        ld l,a
        and 3
        ld h,a
        ld a,l
        and $80
        ld l,a
        ld b,8
        ld d,0
.key:   ld a,18
        ld e,h
        call crtc_set
        ld a,19
        ld e,l
        call crtc_set
        ld a,16                 ; the light pen's latch opens as it is read
        out (CRTC),a
        in a,(CRTCDATA)
        ld a,31
        out (CRTC),a
        out (CRTCDATA),a
        in a,(CRTC)
        rlca
        rlca                    ; bit 6
        rr d
        ld a,l
        add a,$10
        ld l,a
        djnz .key
        xor a
        out (LATCH),a
        ei
        ld a,d
        pop hl
        pop de
        pop bc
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
        ld a,c
        rrca
        rrca
        and 3
        ld de,SCREEN+12*64
        add hl,de
        ld de,64
        or a
        jr z,.done
.down:  add hl,de
        dec a
        jr nz,.down
.done:  ld (CURSOR),hl
        ret

putscr: push hl
        push de
        ld hl,(CURSOR)
        cp 13
        jr z,.new
        ld (hl),a
        inc hl
        jr .put
.new:   ld a,l
        and $C0
        ld l,a
        ld de,64
        add hl,de
.put:   ld (CURSOR),hl
        pop de
        pop hl
        ret

        include ../common/z80_ram_test.asm
        include ../common/z80_report.asm
        include ../common/z80_wait.asm
        include ../common/z80_wd.asm

        align 2
VECTOR: dw tick
wanted: db $FF,$FF,$FF,$FF,$FF,$FF,$FF,$CF
tones:  db 200,60,150,80,100,120,60,200,30,250
crtc_table: db $6B,$40,$51,$37,$12,$09,$10,$12,$48,$0F,$60,$0F,0,0,$03,$F8

t_title: db "TEST ROM - MICROBEE",13,"32K OF RAM ",0
t_screen: db ", SCREEN, CHARACTERS AND COLOURS ",0
t_banks: db 13,"BANKS ",0
t_upper: db ", ABOVE ",0
t_roms: db 13,"ROMS ",0
t_font: db 13,"FONT ",0
t_loops: db 13,"LOOPS A TICK ",0
t_clock: db ", CLOCK ",0
t_disk: db ", DISK ",0
t_sound: db 13,"SOUND ",0
t_done: db "DONE",0
