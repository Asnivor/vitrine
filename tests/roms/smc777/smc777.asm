; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for Sony's SMC-777 and SMC-777C: 16K, which stands in for its system's. It tests the RAM, with what is
; beneath the ROM, and the picture's four memories; shows text in 80 columns with each attribute, 40 columns, and both kinds of
; graphics, on the C with a palette; counts loops between the field's interrupts; asks the disk controller, the keyboard's
; processor and the kanji board; plays the speaker and the SN76489; and shows the keyboard's codes and the joysticks.
        cpu z80
TEXT    equ $10                 ; the ports of the memories by their high part: text 00, attributes 08, characters 10
CRTC    equ $18
KEYS    equ $1A
KEYSTAT equ $1B                 ; bit 0 a code
SINGLE  equ $1C                 ; bits 0 to 2 say which output, bit 4 is its value
MODE    equ $20
FIELD   equ $21
BORDER  equ $23
DISK    equ $30
STICKS  equ $51
LEVELS  equ $52
SN      equ $53
KANJI   equ $7E
FAR_PORT equ SINGLE
FAR_ROM equ $00
FAR_RUN equ $9000
VARS    equ $8000
STICK1  equ VARS+8
STICK2  equ VARS+9
REPORT  equ $8100
STACK   equ $9000
SCREEN  equ 0
PITCH   equ 80
COLUMNS equ 80
ROWS    equ 14

        org 0
        di
        jp start
        ds $38-$,$FF
        jp tick
start:  xor a
        out (FIELD),a
        ld d,$40
        ld c,$C0
        ld ix,.tested
        jp ram_test
.tested:
        ld sp,STACK
        push de
        ld hl,REPORT
        ld (RPTR),hl
        ld hl,crtc
        ld b,16
        xor a
.crtc:  out (CRTC),a
        push af
        ld a,(hl)
        inc hl
        out (CRTC+1),a
        pop af
        inc a
        djnz .crtc
        call memories
        push af
        ld a,$08                ; 80 columns, and 640 dots
        out (MODE),a
        ld a,1
        out (BORDER),a
        ld hl,letters           ; 20 to 5F and, reversed, A0 to DF
        ld de,$1100
.font:  ld b,e
        ld c,d
        ld a,(hl)
        out (c),a
        set 2,c
        cpl
        out (c),a
        inc hl
        inc de
        ld a,d
        cp $13
        jr nz,.font
        ld hl,0
.clear: ld a,' '
        call cell
        inc hl
        bit 3,h
        jr z,.clear

        ld hl,t_title
        call print
        in a,(SINGLE)
        and $10
        ld hl,t_c
        call z,print
        ld hl,t_ram
        call print
        pop af
        pop de
        push af
        ld a,e
        or a
        call verdict
        ld hl,t_beneath
        call print
        ld a,$10
        ld d,0
        ld c,$40
        call far_test
        call far_say
        ld hl,t_picture
        call print
        pop af
        or a
        call verdict
        ld a,1
        out (FIELD),a
        im 1
        ei
        ld hl,t_loops
        call print
        call count_loops
        ld hl,t_disk
        call print
        xor a
        out (DISK+4),a
        ld c,DISK
        call wd_test
        ld hl,t_keyboard        ; its processor is asked for F1's three codes
        call print
        ld a,$10
        out (KEYS),a
        ld a,$81
        out (KEYSTAT),a
        ld b,3
.code:  in a,(KEYSTAT)
        and 4
        jr z,.code
        in a,(KEYS)
        call hex
        djnz .code
        xor a
        out (KEYSTAT),a
        ld hl,t_kanji
        call print
        ld a,$30
        out (KANJI),a
        ld a,$20
        out (KANJI+1),a
        ld bc,$0100+KANJI
        in a,(c)
        call hex
        inc b
        in a,(c)
        call hex

        ld hl,80*14             ; two rows of the attributes, which the clearing loop's cell would make white
        ld c,0
.attribute:
        ld a,l
        and 15
        add a,'A'
        call cell
        push bc
        ld a,c
        ld b,l
        push hl
        set 3,h
        ld c,h
        out (c),a
        pop hl
        pop bc
        inc hl
        inc c
        bit 7,c
        jr z,.attribute
        call bars
        ld b,20
        call wait
        xor a                   ; 320 dots
        out (MODE),a
        ld b,20
        call wait
        ld a,$80                ; 40 columns, both pages
        out (MODE),a
        ld b,10
        call wait
        ld a,$C0
        out (MODE),a
        ld b,10
        call wait
        ld a,$28                ; the fourth colour white
        out (MODE),a
        ld b,10
        call wait
        ld a,$11                ; no picture
        out (SINGLE),a
        ld b,5
        call wait
        ld a,$01
        out (SINGLE),a
        call palette
        xor a
        out (MODE),a

        ld hl,t_sound
        call print
        ld c,40
.pitch: ld d,150
.click: ld a,d
        rrca
        ld a,$05
        jr c,.low
        ld a,$15
.low:   out (SINGLE),a
        ld b,c
.hold:  djnz .hold
        dec d
        jr nz,.click
        ld a,c
        add a,40
        ld c,a
        jr nc,.pitch
        call sn_quiet
        call sn_play
        ld hl,t_done
        call print
        ld hl,$FFFF
        ld (STICK1),hl
        ld a,$80
        out (KEYS),a
look:   in a,(KEYSTAT)
        rrca
        jr nc,.stick
        in a,(KEYS)
        call hex
        ld a,$80
        out (KEYS),a
.stick: ld bc,$0100+STICKS
        ld hl,STICK1
        ld d,$1F
        call stick
        dec b
        inc hl
        ld d,$7F
        call stick
        jr look
; The lines D of the socket BC, when they aren't as they were at HL
stick:  in a,(c)
        and d
        cp (hl)
        ret z
        ld (hl),a
        push af
        ld a,'/'
        call putc
        pop af
        jp hex

sn_write:
        out (SN),a
        ret
pause:  push bc
        ld b,8
        call wait
        pop bc
        ret

; The character A in the cell HL, white
cell:   push bc
        push hl
        ld b,l
        ld c,h
        out (c),a
        set 3,c
        ld a,$80
        out (c),a
        pop hl
        pop bc
        ret

; Tests the text, its attributes, the characters and the graphics; A = 0 if all of them are good
memories:
        ld de,$0000             ; the port, and the faults
        ld b,0
.write: ld c,d                  ; first a byte that depends on the whole address
        ld a,b
        rlca
        xor d
        out (c),a
        inc b
        jr nz,.write
        call .next
        jr nz,.write
.read:  ld c,d
        in h,(c)
        ld a,b
        rlca
        xor d
        cp h
        jr z,.same
        ld e,1
.same:  cpl
        out (c),a
        in h,(c)
        cp h
        jr z,.other
        ld e,1
.other: xor a
        out (c),a
        inc b
        jr nz,.read
        call .next
        jr nz,.read
        ld a,e
        ret
.next:  inc d                   ; from 17 to 80, and from FF to the end
        ld a,d
        cp $18
        jr nz,.go
        ld d,$80
.go:    ld a,d
        or a
        ret

; Behind the last nine rows the sixteen colours
bars:   ld de,160*16
.byte:  push de
        ld hl,-160*16
        add hl,de
        ld bc,-160
.column:
        add hl,bc
        jr c,.column
        sbc hl,bc               ; the carry is clear
        ld a,l
        ld h,-1
.ten:   inc h
        sub 10
        jr nc,.ten
        ld a,h
        rlca
        rlca
        rlca
        rlca
        or h
        ld h,a
        ld a,d
        or $80
        ld c,a
        ld b,e
        ld l,8                  ; the eight lines are 4K apart
.line:  out (c),h
        ld a,c
        add a,$10
        ld c,a
        dec l
        jr nz,.line
        pop de
        inc de
        ld a,e
        cp 4000&$FF
        jr nz,.byte
        ld a,d
        cp 4000/256
        jr nz,.byte
        ret

; Sixteen shades for the C's board, which the graphics then have
palette:
        ld b,0
.colour:
        ld a,b                  ; the number for red, its complement for green, half for blue
        rlca
        rlca
        rlca
        rlca
        ld c,LEVELS
        out (c),a
        set 4,b
        cpl
        out (c),a
        res 4,b
        set 5,b
        cpl
        rrca
        and $F0
        out (c),a
        res 5,b
        inc b
        bit 4,b
        jr z,.colour
        ld a,$17
        out (STICKS),a
        ret

crtc:   db 127,80,96,$3A,31,6,25,28,$A0,7,$20,0,0,0,0,0
t_title: db "VITRINE TESTS THE SMC-777",0
t_c:    db "C",0
t_ram:  db 13,"RAM 48K ",0
t_beneath: db 13,"BENEATH THE ROM ",0
t_picture: db 13,"PICTURE RAM 38K ",0
t_loops: db 13,"LOOPS A FIELD ",0
t_disk: db 13,"DISK ",0
t_keyboard: db 13,"F1 ",0
t_kanji: db 13,"KANJI ",0
t_sound: db 13,"SOUND",0
t_done: db " DONE",13,0
        include "../common/z80_ram_test.asm"
        include "../common/z80_far.asm"
        include "../common/z80_report.asm"
        include "../common/z80_text.asm"
        include "../common/z80_tick.asm"
        include "../common/z80_wait.asm"
        include "../common/z80_wd.asm"
        include "../common/z80_sn76489.asm"
read_line:                      ; keys_look isn't used
at_line:
key_wanted equ 0
KEYLINES equ 1
        align 256
letters:
        font 8
