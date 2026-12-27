; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Cambridge Z88: 128K in the system's place, the first four banks here and the others in
; banks.asm. It tests the RAM inside and finds what is in the three slots (RAM, which it tests, flash memory and EPROMs,
; which it writes to in slot 3), tries Blink's banks, its RAM at the bottom, its clock, its interrupts, its snoozing and its
; serial port turned back on itself, counts loops between two interrupts, plays the loudspeaker, and shows the LCD's
; characters in every way they can be shown; and then shows every key.
        cpu z80
PB0     equ $70                 ; the LCD's fonts and screen, their high bits on the upper address lines
PB1     equ $71
PB2     equ $72
PB3     equ $73
SBR     equ $74
COM     equ $B0
INT     equ $B1
KEYS    equ $B2
EPR     equ $B3
TACK    equ $B4
TMK     equ $B5
CLOCK   equ $D0
SR0     equ $D0                 ; the banks in the processor's four quarters
SR1     equ $D1
SR3     equ $D3
RXD     equ $E0
RXC     equ $E2
TXD     equ $E3
TXC     equ $E4
UIT     equ $E5
LCDON   equ $01
RAMBANK equ $20
WINDOW  equ $4000
RAM     equ $C000               ; the first bank of RAM: its first 256 bytes get the banks' numbers
VARS    equ $C100
BASE    equ VARS+8              ; the slot's first bank
BANKS   equ VARS+9
SIGNALS equ VARS+10
key_wanted equ VARS+32
REPORT  equ $C140
STACK   equ $C800
SCREEN  equ $C800
USER    equ $D000
USERBIG equ $D800
BELOW   equ $E000               ; a routine that must not be in the ROM
KEYLINES equ 8

        org $0000
        di
        ld a,RAMBANK
        out (SR3),a
        ld a,LCDON+$10          ; the clock from nought
        out (COM),a
        ld a,LCDON
        out (COM),a
        ld d,RAM>>8
        ld c,$40
        ld ix,start
        jp ram_test

        org $0038
        push af
        push hl
        ld a,1
        out (TACK),a
        ld hl,TICKS
        inc (hl)
        pop hl
        pop af
        ei
        ret

start:  ld sp,STACK
        push de
        ld hl,REPORT
        ld (RPTR),hl
        ld hl,key_wanted
        ld b,KEYLINES
.keys:  ld (hl),$FF
        inc hl
        djnz .keys
        call lcd
        im 1
        ld a,1                  ; the ticks alone: a hundred a second
        out (TMK),a
        ld a,$07
        out (TACK),a
        ld a,$03
        out (INT),a
        ei

        ld hl,t_title
        call print
        pop de
        ld a,e
        push af
        ld a,RAMBANK
        ld b,$20
        call count_banks
        pop af
        ld e,a
        ld b,1
        call test_banks
        ld a,1
.slot:  push af
        call slot
        pop af
        inc a
        cp 4
        jr nz,.slot
        call rom_banks
        call low_ram
        ld hl,t_loops
        call print
        call count_loops
        call snooze
        call clock
        call serial
        call sound
        call show
        ld hl,t_done
        call print
.look:  call keys_look
        jr .look

test_ram:                       ; as ram_test, with a stack
        ld ix,.back
        jp ram_test
.back:  ret

; A: the first bank, B: how many there can be. Each gets its number, the last one first, and those that keep it are counted
; in BANKS.
count_banks:
        ld (BASE),a
        push bc
.mark:  ld a,(BASE)
        add a,b
        dec a
        out (SR1),a
        ld a,b
        dec a
        ld (WINDOW+$10),a
        djnz .mark
        pop bc
        ld c,0
.count: ld a,(BASE)
        add a,c
        out (SR1),a
        ld a,(WINDOW+$10)
        cp c
        jr nz,.done
        inc c
        djnz .count
.done:  ld a,c
        ld (BANKS),a
        ret

; Tests the banks counted, from number B on, but no more than eight; E has the faults so far.
test_banks:
        ld a,(BANKS)
        call hex
        push de
        ld hl,t_banks
        call print
        pop de
.next:  ld a,(BANKS)
        cp b
        jr z,.done
        bit 3,b
        jr nz,.done
        ld a,(BASE)
        add a,b
        out (SR1),a
        push bc
        push de
        ld d,WINDOW>>8
        ld c,$40
        call test_ram
        ld a,e
        pop de
        or e
        ld e,a
        pop bc
        inc b
        jr .next
.done:  ld a,e
        or a
        jp verdict

; What is in slot A.
slot:   push af
        ld hl,t_slot
        call print
        pop af
        push af
        add a,'0'
        call putc
        ld a,' '
        call putc
        pop af
        rrca
        rrca
        ld (BASE),a
        out (SR1),a
        ld hl,WINDOW            ; Intel's flash memory says who it is
        ld (hl),$FF
        ld (hl),$90
        ld a,(hl)
        inc hl
        ld b,(hl)
        dec hl
        ld (hl),$FF
        cp $89
        jr nz,.amd
        call .identity
        call third
        ret nz
        ld a,LCDON+$02          ; its 12 volts
        out (COM),a
        ld hl,WINDOW+$1234
        ld (hl),$40
        ld (hl),$A5
        ld bc,0
.busy:  bit 7,(hl)
        jr nz,.ready
        djnz .busy
        dec c
        jr nz,.busy
.ready: ld (hl),$FF
        ld a,LCDON
        out (COM),a
.written:
        ld hl,t_written
        call print
        ld a,(WINDOW+$1234)
        cp $A5
        jp verdict
.identity:
        call hex
        ld a,b
        call hex
        ld hl,t_flash
        jp print
.amd:   call unlock
        ld (hl),$90
        ld hl,WINDOW
        ld a,(hl)
        inc hl
        ld b,(hl)
        ld (hl),$F0
        cp $01
        jr nz,.other
        call .identity
        call third
        ret nz
        call unlock
        ld (hl),$A0
        ld hl,WINDOW+$1234
        ld (hl),$A5
        ld bc,0
.wait:  ld a,(hl)
        cp $A5
        jr z,.written
        djnz .wait
        dec c
        jr nz,.wait
        jr .written
.other: ld a,(BASE)
        ld b,$40
        call count_banks
        ld a,(BANKS)
        or a
        ld b,0
        ld e,0
        jp nz,test_banks
        call third              ; an EPROM, small or large, takes a byte from slot 3 alone
        jr nz,.empty
        ld a,(BASE)
        out (SR1),a
        ld b,$48
        call blow
        jr z,.eprom
        ld b,$69
        call blow
        jr z,.eprom
.empty: ld hl,t_nothing
        jp print
.eprom: ld a,b
        call hex
        ld hl,t_eprom
        jp print

third:  ld a,(BASE)             ; Z: slot 3
        cp $C0
        ret

unlock: ld hl,WINDOW+$555
        ld (hl),$AA
        ld a,l
        ld hl,WINDOW+$2AA
        ld (hl),a
        ld hl,WINDOW+$555
        ret

blow:   ld a,b                  ; Z: the EPROM took it with these signals
        out (EPR),a
        ld a,$0A                ; the voltage and the pulse, and no LCD
        out (COM),a
        ld hl,WINDOW+$1234
        ld (hl),$A5
        ld a,LCDON
        out (COM),a
        ld a,(hl)
        cp $A5
        ret

; The ROM's eight banks each end their halves with the half's number, and come twice.
rom_banks:
        ld hl,t_rom
        call print
        ld bc,$1000
        ld e,0
.bank:  ld a,c
        out (SR1),a
        and 7
        add a,a
        ld l,a
        ld a,(WINDOW+$1FFF)
        sub l
        or e
        ld e,a
        inc l
        ld a,(WINDOW+$3FFF)
        sub l
        or e
        ld e,a
        ld a,c                  ; the first quarter shows a half: the even bank's
        out (SR0),a
        and 6
        add a,a
        ld l,a
        ld a,c
        and 1
        add a,l
        ld l,a
        ld a,($3FFF)
        sub l
        or e
        ld e,a
        inc c
        djnz .bank
        xor a
        out (SR0),a
        or e
        jp verdict

; The first bank of RAM in the first 8K, where the ROM and the interrupt's routine are otherwise.
low_ram:
        ld hl,t_low
        call print
        ld hl,.there
        ld de,BELOW
        ld bc,.end-.there
        ldir
        ld a,$A7
        ld (RAM+$10),a
        di
        call BELOW
        ei
        cp $A7
        jp verdict
.there: ld a,LCDON+$04
        out (COM),a
        ld a,($0010)
        ld b,a
        ld a,LCDON
        out (COM),a
        ld a,b
        ret
.end:

; Reads of the keyboard that stop the processor until there is a key or an interrupt: one a tick.
snooze: ld hl,t_snooze
        call print
        ld a,$83
        out (INT),a
        ld d,0
        halt
        ld a,(TICKS)
        add a,10
        ld e,a
.read:  ld bc,KEYS
        in a,(c)
        inc d
        ld a,(TICKS)
        cp e
        jr nz,.read
        ld a,$03
        out (INT),a
        ld a,d
        jp hex

clock:  ld hl,t_clock
        call print
        ld a,LCDON+$10
        out (COM),a
        ld a,LCDON
        out (COM),a
        ld b,110                ; 1.1 seconds
        call wait
        in a,(CLOCK+1)
        push af
        in a,(CLOCK)            ; 5 ms each
        ld b,a
        pop af
        dec a
        ld c,a
        ld a,b
        cp 19
        jr c,.wrong
        cp 22
        jr nc,.wrong
        ld a,c
        or a
.wrong: jp verdict

; The serial port hears itself: all 256 bytes, at 38400 baud.
serial: ld hl,t_serial
        call print
        ld a,$E7                ; reset, turned back on itself, eight bits
        out (RXC),a
        ld a,$C7
        out (RXC),a
        ld a,$67
        out (TXC),a
        ld d,0
        ld e,0
.byte:  ld b,$06                ; the start and stop bits
        ld c,TXD
        out (c),d
        ld b,0
.wait:  in a,(UIT)
        bit 2,a
        jr nz,.there
        djnz .wait
        ld e,1
.there: in a,(RXD)
        sub d
        or e
        ld e,a
        inc d
        jr nz,.byte
        ld a,e
        or a
        jp verdict

; Blink's own 3200 Hz, then tones by hand.
sound:  ld hl,t_sound
        call print
        ld a,LCDON+$80
        out (COM),a
        ld a,(TICKS)
        add a,20
        ld hl,TICKS
.tick:  cp (hl)
        jr nz,.tick
        ld hl,tones
        ld e,5
.tone:  ld b,(hl)
        inc hl
        ld d,(hl)
        inc hl
        ld a,LCDON
.half:  out (COM),a
        ld c,b
.hold:  nop
        dec c
        jr nz,.hold
        xor $40
        dec d
        jr nz,.half
        dec e
        jr nz,.tone
        ld a,LCDON
        out (COM),a
        ret

; The fonts and the screen, all spaces: 106 of six dots, and then nothing.
lcd:    ld bc,$0400+PB0
        ld a,$08                ; &81000: this RAM, by 512
        out (c),a
        ld bc,PB1
        ld a,$02                ; &02000: the ROM, by 4K
        out (c),a
        ld bc,PB2
        ld a,$02                ; &04000: its second bank, by 8K
        out (c),a
        ld bc,$0100+PB3
        ld a,$03                ; &81800, by 2K
        out (c),a
        ld hl,SCREEN
        ld (CURSOR),hl
        ld c,8
.row:   ld b,106
.space: ld (hl),' '
        inc hl
        ld (hl),0
        inc hl
        djnz .space
        ld b,22
.null:  ld (hl),0
        inc hl
        ld (hl),$34
        inc hl
        djnz .null
        dec c
        jr nz,.row
        ld hl,USER              ; steps, bars and chequers
        ld b,0
.user:  ld a,l
        rrca
        rrca
        rrca
        and 7
        add a,l
        ld e,a
        ld d,0
        push hl
        ld hl,shapes
        ld a,e
        and 15
        ld e,a
        add hl,de
        ld a,(hl)
        pop hl
        ld (hl),a
        push hl
        ld de,USERBIG-USER
        add hl,de
        ld (hl),a
        pop hl
        inc l
        djnz .user
        ld bc,$0100+SBR
        ld a,$01                ; &80800, by 2K
        out (c),a
        ret

; A row with the characters in every way: groups of an attribute, the first character and how many.
show:   ld hl,ways
        ld de,SCREEN+5*256
.group: ld a,(hl)
        cp $FF
        jr z,.rest
        ld c,a
        inc hl
        ld a,(hl)
        inc hl
        ld b,(hl)
        inc hl
.one:   ld (de),a
        inc a
        inc e
        push af
        ld a,c
        ld (de),a
        pop af
        inc e
        djnz .one
        jr .group
.rest:  xor a
        ld (de),a
        inc e
        ld a,$34
        ld (de),a
        inc e
        jr nz,.rest
        ret

putscr: push hl
        ld hl,(CURSOR)
        cp 13
        jr z,.new
        ld (hl),a
        inc hl
        inc hl
        jr .put
.new:   ld l,0
        inc h
.put:   ld (CURSOR),hl
        pop hl
        ret

read_line:
        push bc
        ld b,c
        inc b
        ld a,$7F                ; this line's bit low
.turn:  rlca
        djnz .turn
        ld b,a
        ld c,KEYS
        in a,(c)
        cpl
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
        add a,a
        ld l,a
        ld a,c
        rrca
        rrca
        and 3
        add a,(SCREEN>>8)+6
        ld h,a
        bit 3,c
        jr z,.done
        dec h
        ld l,80
.done:  ld (CURSOR),hl
        ret

        include ../common/z80_ram_test.asm
        include ../common/z80_report.asm
        include ../common/z80_wait.asm

tones:  db 200,60,150,80,100,120,60,200,30,250
shapes: db $FF,$81,$BD,$A5,$A5,$BD,$81,$FF,$AA,$55,$AA,$55,$CC,$33,$CC,$33
ways:   db $00,'A',6,$10,'A',6,$04,'A',6,$14,'A',6,$02,'A',6,$12,'A',6,$08,'A',6,$18,'A',6,$38,'A',2
        db $01,$C0,8,$20,'A',6,$30,'A',6,$24,'A',6,$28,'A',6,$23,$00,8,$FF

t_title: db "TEST ROM - CAMBRIDGE Z88",13,"RAM INSIDE: ",0
t_banks: db " BANKS ",0
t_slot: db ", SLOT ",0
t_flash: db " FLASH",0
t_written: db ", WRITTEN ",0
t_eprom: db " EPROM GOOD",0
t_nothing: db "NOTHING",0
t_rom:  db 13,"ROM BANKS ",0
t_low:  db ", RAM BELOW ",0
t_loops: db 13,"LOOPS A TICK ",0
t_snooze: db ", SNOOZES ",0
t_clock: db ", CLOCK ",0
t_serial: db ", SERIAL ",0
t_sound: db 13,"SOUND ",0
t_done: db "DONE",0
        ds $1FFF-$,$FF
        db 0
        ds 256,0                ; the small letters' font, by 8
        font 8, narrow
        ds $3FFF-$,0
        db 1
        ds 256,0                ; the large ones'
        font 8
        ds $5FFF-$,0
        db 2
        ds $1FFF,0
        db 3
        ds $1FFF,0
        db 4
        ds $1FFF,0
        db 5
        ds $1FFF,0
        db 6
        ds $1FFF,0
        db 7
