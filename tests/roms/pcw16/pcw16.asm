; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Amstrad PcW16: 8K, which repeats through the flash memory. The picture has 30 lines of text,
; each line of dots shown twice by the table of pointers, and under them the modes of 4 and of 16 colours. It draws:
;   the RAM it uses, and how many pages there are
;   loops counted between two of the picture's interrupts, run from the flash and from the RAM
;   the flash memory's maker and type, a byte written and its block erased
;   the clock, and the interrupts in one of its seconds
;   the keyboard's answer to EE, the floppy controller's to two commands, the lines of the second serial port
;   the beeper, and then what comes from the keyboard and the mouse
        cpu z80
P_MOUSE equ $20
P_FREE  equ $28
P_DRIVE equ $1A
P_FDC   equ $1C
P_PRN   equ $38
P_INKS  equ $E0
P_BANK  equ $F0
P_KEYS  equ $F4
P_KCTRL equ $F5
P_VIDEO equ $F7
P_SYS   equ $F8
P_CLOCK equ $F9                 ; 256ths, seconds, minutes, hours, day, month, year

SCREEN  equ $4000               ; 240 lines of 80 bytes
BARS4   equ $8C00
BARS16  equ $8C50
COPY    equ $C000               ; the text, 64 to a line
VAR     equ $C800
TICKS   equ VAR                 ; the picture's interrupts
CURSOR  equ VAR+2
HEAD    equ VAR+4               ; the queue of what came
TAIL    equ VAR+5
QUEUE   equ $C900
MOVED   equ $CA00               ; the loop, in RAM
STACK   equ $CF00
TABLE   equ $FC00               ; the pointers
RAM_FIRST equ $40
RAM_END equ 0

        org $0000
        di
        im 1
        jp start

        org $0038
        push af
        push bc
        push hl
        in a,(P_SYS)
        ld b,a
        bit 0,b
        jr z,.keys
        in a,(P_VIDEO)          ; how many there were: that ends it
        and 15
        ld c,a
        ld a,(TICKS)
        add a,c
        ld (TICKS),a
.keys:  bit 1,b
        jr z,.mouse
        in a,(P_KEYS)
        call keep
.mouse: bit 4,b
        jr z,.done
.more:  in a,(P_MOUSE+5)
        rra
        jr nc,.done
        in a,(P_MOUSE)
        call keep
        jr .more
.done:  pop hl
        pop bc
        pop af
        ei
        reti

keep:   push af
        ld a,(HEAD)
        ld l,a
        inc a
        ld (HEAD),a
        ld h,QUEUE/256
        pop af
        ld (hl),a
        ret

start:  ld a,$81                ; the RAM's first pages, each where its number says
        out (P_BANK+1),a
        inc a
        out (P_BANK+2),a
        inc a
        out (P_BANK+3),a
        include "../common/ram8080.asm"
        ld sp,STACK
        push bc                 ; C = a fault

; ---- how many pages there are: each gets its number, from the top ----
        ld a,$FF
.number:  out (P_BANK+2),a
        ld hl,$8000
        ld (hl),a
        res 7,(hl)              ; where there is no RAM it reads FF
        dec a
        cp $7F
        jr nz,.number
        ld b,0
        ld a,$80
.pages: out (P_BANK+2),a
        ld c,a
        res 7,c
        ld a,($8000)
        cp c
        jr nz,.other
        inc b
.other: ld a,c
        set 7,a
        inc a
        jr nz,.pages
        ld a,$82
        out (P_BANK+2),a
        push bc                 ; B = pages

; ---- the picture ----
        call clear_copy
        ld hl,SCREEN
        ld de,SCREEN+1
        ld bc,240*80-1
        ld (hl),0
        ldir
        ld hl,VAR
        ld de,VAR+1
        ld bc,$FF
        ld (hl),0
        ldir
        ld hl,BARS4             ; stripes of every ink
        ld b,80
.four:  ld (hl),$1B
        inc hl
        djnz .four
        xor a
        ld b,80
.sixteen: ld (hl),a
        inc hl
        add a,$11
        djnz .sixteen
        ld hl,TABLE
        ld de,SCREEN/16
        ld b,224                ; twice as many lines
.point: call twice
        push hl
        ld hl,5
        add hl,de
        ex de,hl
        pop hl
        djnz .point
        ld de,BARS4/16+$4000
        ld b,8
.lines4: call twice
        djnz .lines4
        ld de,BARS16/16+$8000
        ld b,8
.lines16: call twice
        djnz .lines16
        ld hl,inks
        ld bc,16*256+P_INKS
.ink:   ld a,(hl)
        out (c),a
        inc hl
        inc c
        djnz .ink
        ld a,$5B                ; shown, with a border
        out (P_VIDEO),a
        ld a,$07
        out (P_SYS),a

        ld hl,t_title
        call print
        pop de                  ; the pages
        pop bc
        ld hl,$0200
        ld (CURSOR),hl
        ld hl,t_ram
        call print
        ld a,c
        or a
        call verdict
        ld hl,t_pages
        call print
        ld a,d
        call hex

; ---- the speed ----
        ld hl,$0300
        ld (CURSOR),hl
        ld hl,t_loops
        call print
        ei
        call loops
        call hex4
        ld hl,t_loops2
        call print
        ld hl,loops
        ld de,MOVED
        ld bc,loops_end-loops
        ldir
        call MOVED
        call hex4

; ---- the flash memory: page 3F is in its last block ----
        ld hl,$0400
        ld (CURSOR),hl
        ld hl,t_flash
        call print
        ld a,$3F
        out (P_BANK+2),a
        ld hl,$8000
        ld (hl),$90
        ld a,(hl)
        call hex
        inc hl
        ld a,(hl)
        call hex
        ld hl,t_write
        call print
        ld hl,$8000
        ld (hl),$40
        ld (hl),$5A
        call flash_ready
        ld a,(hl)
        cp $5A
        call verdict
        ld hl,t_erase
        call print
        ld hl,$8000
        ld (hl),$20
        ld (hl),$D0
        call flash_ready
        ld a,(hl)
        inc a
        call verdict
        ld a,$82
        out (P_BANK+2),a

; ---- the clock ----
        ld hl,$0500
        ld (CURSOR),hl
        ld hl,t_clock
        call print
        ld bc,5*256+P_CLOCK+6   ; the year from 1980, the month, the day, hours and minutes
.clock: in a,(c)
        call hex
        dec c
        djnz .clock
        ld hl,t_second
        call print
        call next_second
        ld c,a
        call next_second
        sub c
        call hex

; ---- the keyboard's echo: a byte to it is sent by hand ----
        ld hl,$0600
        ld (CURSOR),hl
        ld hl,t_echo
        call print
        di
        ld a,$02                ; its clock is held
        out (P_KCTRL),a
        ld a,$EE
        out (P_KEYS),a
        ld a,$83                ; with odd parity, and the data line low
        out (P_KCTRL),a
        ld a,$01
        out (P_KCTRL),a
.gone:  in a,(P_SYS)
        and 2
        jr z,.gone
        ld a,$04
        out (P_KCTRL),a
        xor a
        out (P_KCTRL),a
.back:  in a,(P_SYS)
        and 2
        jr z,.back
        in a,(P_KCTRL)
        and $C0                 ; parity and the stop bit
        ld c,a
        in a,(P_KEYS)
        call hex
        ld a,c
        call hex
        ei

; ---- the floppy controller, out of its reset ----
        ld hl,t_disk
        call print
        xor a
        out (P_DRIVE),a
        ld a,$1C                ; drive A turns
        out (P_DRIVE),a
        halt
        ld a,8
        call fdcout
        call fdcin
        call hex
        call fdcin
        ld a,4
        call fdcout
        xor a
        call fdcout
        call fdcin
        call hex
        in a,(P_FDC+3)          ; the disk was changed
        and $80
        call hex

; ---- the serial ports: the mouse at 1200 baud ----
        ld hl,t_lines
        call print
        in a,(P_FREE+6)
        call hex
        ld a,$80
        out (P_MOUSE+3),a
        ld a,96
        out (P_MOUSE),a
        xor a
        out (P_MOUSE+1),a
        ld a,3
        out (P_MOUSE+3),a
        ld a,$0B
        out (P_MOUSE+4),a
        ld a,1
        out (P_MOUSE+1),a

; ---- a letter for the printer ----
        ld a,'V'
        out (P_PRN),a
        ld a,1
        out (P_PRN+2),a
        xor a
        out (P_PRN+2),a

; ---- the beeper, three times ----
        ld c,3
.beep:  ld a,$0B
        out (P_SYS),a
        ld b,15
.on:    halt
        djnz .on
        ld a,$0C
        out (P_SYS),a
        ld b,15
.off:   halt
        djnz .off
        dec c
        jr nz,.beep

        ld hl,$0800
        ld (CURSOR),hl
        ld hl,t_keys
        call print
key:    ld hl,HEAD
        ld a,(TAIL)
        cp (hl)
        jr z,key
        ld l,a
        ld h,QUEUE/256
        inc a
        ld (TAIL),a
        ld a,(hl)
        call hex
        ld hl,(CURSOR)
        ld a,l
        cp 64
        jr nz,key
        ld l,0
        inc h
        ld (CURSOR),hl
        jr key

; Loops of 29 cycles and their waits between two of the picture's interrupts, in HL
loops:  ld de,TICKS
        ld hl,0
        ld a,(de)
.edge:  ld b,a
        ld a,(de)
        cp b
        jr z,.edge
        ld b,a
.count: inc hl
        ld a,(de)
        cp b
        jr z,.count
        ret
loops_end:

; the chip's status until it is done, and then what is in it again
flash_ready:
        ld a,(hl)
        rla
        jr nc,flash_ready
        ld (hl),$FF
        ret

; the interrupts so far, in A, as a second begins
next_second:
        in a,(P_CLOCK+1)
        ld b,a
.wait:  in a,(P_CLOCK+1)
        cp b
        jr z,.wait
        ld a,(TICKS)
        ret

fdcout: push af
.wait:  in a,(P_FDC)
        and $C0
        cp $80
        jr nz,.wait
        pop af
        out (P_FDC+1),a
        ret
fdcin:  in a,(P_FDC)
        and $C0
        cp $C0
        jr nz,fdcin
        in a,(P_FDC+1)
        ret

; the pointer DE for two lines at HL
twice:  ld (hl),e
        inc hl
        ld (hl),d
        inc hl
        ld (hl),e
        inc hl
        ld (hl),d
        inc hl
        ret

; the character at HL, on line D, column E: 640 bytes to a line of text
glyph:  ld a,d
        rrca                    ; 128 times the line, and then 512 times
        ld b,a
        and $80
        add a,e
        ld e,a
        ld a,b
        and $7F
        adc a,SCREEN/256
        add a,d
        add a,d
        ld d,a
        ld b,8
.row:   ld a,(hl)
        ld (de),a
        inc hl
        ld a,e
        add a,80
        ld e,a
        jr nc,.same
        inc d
.same:  djnz .row
        ret

inks:   db 23,9,31,0,10,11,13,14,15,17,19,20,21,24,29,1

t_title: db "VITRINE TEST ROM - AMSTRAD PCW16",0
t_ram:  db "RAM ",0
t_pages: db ", PAGES ",0
t_loops: db "LOOPS ",0
t_loops2: db ", FROM RAM ",0
t_flash: db "FLASH ",0
t_write: db " WRITTEN ",0
t_erase: db ", ERASED ",0
t_clock: db "CLOCK ",0
t_second: db ", A SECOND ",0
t_echo: db "ECHO ",0
t_disk: db ", DISK ",0
t_lines: db ", LINES ",0
t_keys: db "KEYS  ",0

        include "../common/screen8080.asm"
        include "../common/text8080.asm"
        include "../common/font.asm"
