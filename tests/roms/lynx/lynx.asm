; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Camputers Lynx: 8K for all three, then what the other sockets hold, which tells the models
; apart. It tests the RAM, the picture's planes and the 128K's fourth bank; finds the ROMs; tries the disk controller's
; registers; counts loops between two of the 6845's interrupts; shows the eight colours, the alternative green and a row a
; little further down; plays the DAC; and shows every key.
        cpu z80
KEYBOARD equ $80                ; the line in the port's upper half; written: 2 and 3 the planes' access, 4 the other green
DAC     equ $84
CRTC    equ $86
DISK    equ $50
CONTROL equ $58                 ; 4: RAM at &E000 and not the DOS ROM
VARS    equ $6000
MODEL   equ VARS+8              ; '4', '9' or '1'
BANKS   equ VARS+9              ; the banking's port
STRIDE  equ VARS+10             ; bytes in a line
COLOUR  equ VARS+11             ; 1 red, 2 green, 4 blue
WIDE    equ VARS+12             ; characters in a row
REPORT  equ $6040
STACK   equ $7000
KEYLINES equ 10

        org $0000
        di
        im 1
        ld a,$10
        out (CONTROL),a
        ld d,$60                ; what the planes' tests find goes to E', 1 each
        exx
        ld e,0
        exx
        ld c,$A0
        ld ix,ram_done
        jp ram_test

        org $0038
        jp tick

ram_done:
        ld a,e
        exx
        ld e,a
        exx
        ld a,($4000)
        cp '1'
        jr z,.large
        ld a,$52^$31            ; the second bank, read and written: blue and red
        out ($7F),a
        ld d,$80
        ld c,$20
        ld ix,.blue
        jp ram_test
.blue:  ld a,e
        ex af,af'
        ld d,$C0
        ld c,$20
        ld ix,.red
        jp ram_test
.red:   ex af,af'
        or e
        ex af,af'
        ld a,$04                ; the third: both greens
        out (KEYBOARD),a
        ld a,$54^$31
        out ($7F),a
        ld d,$80
        ld c,$20
        ld ix,.green
        jp ram_test
.green: ex af,af'
        or e
        ex af,af'
        ld d,$C0
        ld c,$20
        ld ix,.planes
        jp ram_test
.large: ld a,$4A^$8C            ; the 128K has them all in its second bank; what the ROM covers can't be read from here
        out ($82),a
        ld d,$60
        ld c,$A0
        ld ix,.fourth
        jp ram_test
.fourth:
        ld a,e
        ex af,af'
        ld a,$19^$8C
        out ($82),a
        ld d,$60
        ld c,$A0
        ld ix,.planes
        jp ram_test
.planes:
        ex af,af'
        or e
        ex af,af'
        xor a
        out ($7F),a
        out ($82),a
        out (KEYBOARD),a

        ld sp,STACK
        exx
        push de                 ; E: the RAM
        exx
        ex af,af'
        push af                 ; A: the picture
        ld a,($4000)
        ld hl,$207F
        cp '1'
        jr nz,.small
        ld hl,$4082
.small: ld (MODEL),a
        ld a,l
        ld (BANKS),a
        ld a,h
        ld (STRIDE),a
        ld (WIDE),a
        ld a,7
        ld (COLOUR),a
        ld hl,crtc_small
        jr nz,.chip
        ld hl,crtc_large
.chip:  xor a
.register:
        out (CRTC),a
        ld b,a
        ld a,(hl)
        out (CRTC+1),a
        inc hl
        ld a,b
        inc a
        cp 16
        jr nz,.register
        call blank
        ld hl,REPORT
        ld (RPTR),hl

        ld hl,t_title
        call print
        ld hl,t_48
        ld a,(MODEL)
        cp '9'
        jr c,.name
        ld hl,t_96
        jr z,.name
        ld hl,t_none
.name:  cp '1'
        jr nz,.named
        ld hl,t_128
.named: call print
        ld hl,t_ram
        call print
        pop hl
        pop de
        push hl
        ld a,e
        or a
        call verdict
        ld hl,t_planes
        call print
        pop af
        or a
        call verdict
        ld hl,t_roms
        call print
        ld hl,$2000
        call print
        ld a,(MODEL)
        cp $FF
        jr z,.time
        xor a                   ; the DOS
        out (CONTROL),a
        ld a,($E000)
        ld hl,$E000
        cp 'D'
        call z,print
        ld hl,t_disk
        call print
        ld a,$07                ; no drive, the motor on
        out (CONTROL),a
        ld c,DISK
        call wd_test
        ld a,$08
        out (CONTROL),a
.time:  ld hl,t_loops
        call print
        ei
        call count_loops

        ld hl,t_colours
        call print
        ld a,0
.colour: ld (COLOUR),a
        ld b,2
.block: ld a,96
        call putscr
        ld a,97
        call putscr
        djnz .block
        ld a,(COLOUR)
        inc a
        cp 8
        jr nz,.colour
        ld a,7
        ld (COLOUR),a

        ld c,1                  ; the DAC: three saws
.saw:   ld b,60
.wave:  ld a,0
.step:  out (DAC),a
        push bc
.hold:  dec c
        jr nz,.hold
        pop bc
        inc a
        cp $40
        jr nz,.step
        djnz .wave
        sla c
        sla c
        ld a,c
        cp 64
        jr nz,.saw

        ld a,$10                ; the other green
        out (KEYBOARD),a
        ld b,12
        call wait
        xor a
        out (KEYBOARD),a
        ld a,13                 ; the picture from its fourth row of lines on
        ld b,16
        call crtc
        ld b,12
        call wait
        ld a,13
        ld b,0
        call crtc
        ld hl,14<<8
        ld (CURSOR),hl
        ld hl,t_done
        call print
.look:  call keys_look
        jr .look

crtc:   out (CRTC),a
        ld a,b
        out (CRTC+1),a
        ret

; Empties the planes, but for bars in the other green
blank:  ld ix,small_planes
        ld a,(MODEL)
        cp '1'
        jr nz,.go
        ld ix,large_planes
.go:    ld a,(BANKS)
        ld c,a
        ld b,4                  ; the stack isn't there to use while the planes are written
.plane: ld a,(ix+0)
        out (c),a
        ld h,(ix+1)
        ld l,0
        ld a,(ix+3)
        ld d,a                  ; what goes there
        ld e,$20                ; pages
.byte:  ld (hl),d
        inc l
        jr nz,.byte
        inc h
        dec e
        jr nz,.byte
        inc ix
        inc ix
        inc ix
        inc ix
        djnz .plane
        xor a
        out (c),a
        ret

; A character at the cursor, in the three planes
putscr: push hl
        push de
        push bc
        push ix
        cp 13
        jr z,.new
        ld ix,small_planes
        ld l,a
        ld a,(STRIDE)
        cp 64
        jr nz,.small
        ld ix,large_planes
.small: ld h,0
        add hl,hl
        add hl,hl
        add hl,hl
        ld de,letters-256
        add hl,de
        ld b,3
.plane: push bc
        push hl
        ld de,(CURSOR)          ; a row is 256 bytes, or 512
        ld a,(STRIDE)
        cp 64
        jr nz,.one
        sla d
.one:   ld a,d
        add a,(ix+1)
        ld d,a
        di
        ld a,(BANKS)
        ld c,a
        ld a,(ix+0)
        out (c),a
        ld a,(COLOUR)
        and (ix+2)
        ld c,0
        jr z,.dark
        dec c
.dark:  ld b,8
.line:  ld a,(hl)
        and c
        ld (de),a
        inc hl
        ld a,(STRIDE)
        add a,e
        ld e,a
        jr nc,.same
        inc d
.same:  djnz .line
        ld a,(BANKS)
        ld c,a
        xor a
        out (c),a
        ei
        pop hl
        pop bc
        inc ix
        inc ix
        inc ix
        inc ix
        djnz .plane
        ld hl,(CURSOR)
        inc l
        ld a,(WIDE)
        cp l
        jr nz,.done
.new:   ld hl,(CURSOR)
        ld l,0
        inc h
.done:  ld (CURSOR),hl
        pop ix
        pop bc
        pop de
        pop hl
        ret

read_line:
        push bc
        ld b,c
        ld c,KEYBOARD
        in a,(c)
        pop bc
        cpl
        ret

at_line:                        ; three to a row
        push hl
        ld a,c
        ld hl,16<<8
        cp KEYLINES
        jr nz,.row
        ld h,21
        jr .there
.row:   cp 3
        jr c,.column
        sub 3
        inc h
        jr .row
.column: or a
        jr z,.there
        ld l,10
        dec a
        jr z,.there
        ld l,20
.there: ld (CURSOR),hl
        pop hl
        ret

; the banking for writing it, its first page, its colour, what it starts with
small_planes:
        db $03,$80,4,0, $03,$C0,1,0, $05,$C0,2,0, $05,$80,0,$CC
large_planes:
        db $C0,$40,4,0, $C0,$00,1,0, $C0,$80,2,0, $C0,$C0,0,$CC
; 48 characters a line and 314 lines, or 96 and 312; a row is four lines
crtc_small: db 47,32,37,$34,77,2,62,68, 0,3,$20,0,0,0,0,0
crtc_large: db 95,64,74,$38,77,0,62,68, 0,3,$20,0,0,0,0,0

t_title: db "TEST ROM - LYNX ",0
t_48:   db "48K",0
t_96:   db "96K",0
t_128:  db "128K",0
t_none: db "48K",0
t_ram:  db 13,"RAM ",0
t_planes: db ", PLANES ",0
t_roms: db 13,"ROMS ",0
t_disk: db 13,"DISK ",0
t_loops: db 13,"LOOPS ",0
t_colours: db 13,13,0
t_done: db "DONE",0

key_wanted: db $F1,$3F,$7F,$3F,$3F,$2F,$2F,$2F,$2F,$3F

letters: font 8
        db $FF,$FF,$FF,$FF,$FF,$FF,$FF,$FF, $AA,$55,$AA,$55,$AA,$55,$AA,$55

        include "../common/z80_ram_test.asm"
        include "../common/z80_report.asm"
        include "../common/z80_tick.asm"
        include "../common/z80_wait.asm"
        include "../common/z80_wd.asm"

        org $2000
        db "SECOND ",0
        org $4000               ; the 96K's third
        db "96K",0
        org $6000               ; the 128K's third
        db "128K",0
        org $8000
        db "DOS",0
        ds $2000-4,$FF
