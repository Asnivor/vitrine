; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Bondwell 2: 4K in the place of the start-up ROM. The picture's memory lies where the ROM
; does, so each letter is drawn by a routine in the upper RAM. The ROM tests the RAM and the picture's, sets up the
; MSM6255 and reads what it can of it, measures the timer, prints a line, tries the disk controller, draws a pattern, and then
; writes each key's line and bit. TEXT in the RAM has the same as the picture.
        cpu z80
PORTA   equ $00                 ; the keyboard's line, the drives and the printer's strobe
PORTB   equ $01                 ; the keys
PORTC   equ $02                 ; what the lower half is
PORTS   equ $03
TIMER   equ $10
LCD     equ $20                 ; and its index
SERIAL  equ $40                 ; and its commands
PRINT   equ $50
FDC     equ $60
RAM     equ 0                   ; the banks
SCREEN  equ 1
ROM     equ 7
HIGH    equ $C000
TEXT    equ $D000
FONT    equ $E000
VARS    equ $F000
CURSOR  equ VARS
ROW     equ VARS+2
COLUMN  equ VARS+3
FAULT   equ VARS+4
HELD    equ VARS+16             ; a byte for each line
STACK   equ $FF00

        org $0000
        di
        ld hl,$8000
        ld de,$8000
        exx
        ld hl,$8000
        ld de,$8000
        ld ix,.high
        jp ramtest
.high:  ld sp,STACK
        ld (FAULT),a
        ld a,$8A                ; port A and half of C give
        out (PORTS),a
        ld a,ROM
        out (PORTC),a
        ld a,$80
        out (PORTA),a
        ld hl,highcode
        ld de,HIGH
        ld bc,highend-highcode
        ldir
        ld hl,letters
        ld de,FONT
        ld bc,512
        ldir
        ld hl,TEXT
        ld (CURSOR),hl
        ld de,TEXT+1
        ld bc,$7FF
        ld (hl),' '
        ldir
        ld hl,HELD
        ld b,10
.clear: ld (hl),0
        inc hl
        djnz .clear
        xor a
        ld (ROW),a
        ld (COLUMN),a
        ld a,RAM
        ld de,$8000
        call HIGH+testbank-highcode
        push af
        ld a,SCREEN
        ld de,$4000
        call HIGH+testbank-highcode
        push af
        call HIGH+wipe-highcode

; ---- the MSM6255: 80 bytes a line, 200 lines, graphics ----
        ld hl,lcd
        ld b,lcdn
.lcd:   ld a,(hl)
        inc hl
        out (LCD+1),a
        ld a,(hl)
        inc hl
        out (LCD),a
        djnz .lcd
        ld hl,t_title
        call print
        ld a,(FAULT)
        call verdict
        ld hl,t_low
        call print
        pop bc
        pop af
        push bc
        call verdict
        ld hl,t_picture
        call print
        pop af
        call verdict
        ld hl,t_lcd
        call print
        ld b,9
.regs:  ld a,9
        sub b
        out (LCD+1),a
        in a,(LCD)
        call hex
        djnz .regs

; ---- the timer: how far it goes in 1000 loops of 24 cycles ----
        ld hl,t_timer
        call print
        ld a,$34
        out (TIMER+3),a
        xor a
        out (TIMER),a
        out (TIMER),a
        ld bc,1000
.loop:  dec bc
        ld a,b
        or c
        jp nz,.loop
        ld a,$00
        out (TIMER+3),a
        in a,(TIMER)
        ld e,a
        in a,(TIMER)
        ld d,a
        ld hl,0
        or a
        sbc hl,de
        call hexword

; ---- the serial port: 4 MHz by 26, and 16 clocks a bit ----
        ld a,$36
        out (TIMER+3),a
        ld a,26
        out (TIMER),a
        xor a
        out (TIMER),a
        ld b,3
.reset: xor a
        out (SERIAL+1),a
        djnz .reset
        ld a,$40
        out (SERIAL+1),a
        ld a,$4E
        out (SERIAL+1),a
        ld a,$27
        out (SERIAL+1),a
        ld hl,t_serial
        call print
        ld a,'S'
        out (SERIAL),a
        ld hl,0
.sent:  inc hl
        in a,(SERIAL+1)
        and 4
        jr z,.sent
        call hexword

; ---- the disk controller ----
        ld hl,t_disk
        call print
        ld a,$A5
        out (FDC+1),a
        ld a,$3C
        out (FDC+2),a
        in a,(FDC+1)
        call hex
        in a,(FDC+2)
        call hex
        ld a,' '
        call putc
        ld a,$90                ; the first drive
        out (PORTA),a
        in a,(PORTC)
        and $E0
        call hex
        ld a,$80
        out (PORTA),a

; ---- the printer, which is busy for the first three seconds ----
        ld hl,t_printer
        call print
        ld de,0
        ld c,8
.busy:  in a,(PORTC)
        and $10
        jr nz,.ready
        dec de
        ld a,d
        or e
        jr nz,.busy
        dec c
        jr nz,.busy
.ready: in a,(PORTC)
        and $10
        call hex
        ld hl,t_line
.print: ld a,(hl)
        or a
        jr z,.printed
        out (PRINT),a
        xor a
        out (PORTA),a
        ld a,$80
        out (PORTA),a
        inc hl
        jr .print
.printed:
        call HIGH+pattern-highcode
        ld hl,t_keys
        call print

; ---- the keyboard: a line at a time, low for a key that is down ----
scan:   ld c,0
.line:  ld a,c
        or $80
        out (PORTA),a
        in a,(PORTB)
        cpl
        ld e,a
        ld hl,HELD
        ld b,0
        add hl,bc
        ld a,(hl)
        cpl
        and e                   ; the new ones
        ld (hl),e
        ld b,8
.bit:   rrca
        jr nc,.up
        push af
        ld a,c
        rlca
        rlca
        rlca
        rlca
        add a,8
        sub b
        call hex
        pop af
.up:    djnz .bit
        inc c
        ld a,c
        cp 10
        jr nz,.line
        jr scan

; A at the cursor, in the picture and in TEXT
putc:   push hl
        push de
        push bc
        ld hl,(CURSOR)
        ld (hl),' '
        cp 10
        jr z,.kept
        ld (hl),a
.kept:  inc hl
        ld (CURSOR),hl
        cp 10
        jr z,.line
        sub 32
        ld l,a
        ld h,0
        add hl,hl
        add hl,hl
        add hl,hl
        ld bc,FONT
        add hl,bc
        push hl
        ld a,(ROW)              ; rows of ten lines, 800 bytes
        ld hl,0
        ld de,800
        or a
        jr z,.top
        ld b,a
.row:   add hl,de
        djnz .row
.top:   ld a,(COLUMN)
        ld e,a
        ld d,0
        add hl,de
        ex de,hl
        pop hl
        call HIGH+draw-highcode
        ld hl,COLUMN
        inc (hl)
        ld a,(hl)
        cp 72
        jr nz,.done
.line:  xor a
        ld (COLUMN),a
        ld hl,ROW
        inc (hl)
.done:  pop bc
        pop de
        pop hl
        ret

lcd:    db 0,$7D, 1,$77, 2,$4F, 3,$63, 5,0, 6,0, 7,0, 8,8
lcdn    equ ($-lcd)/2

; ---- copied to HIGH, for what the ROM is in the way of. No address of its own ----
highcode:
testbank:                       ; bank A, DE bytes from 0. A: the verdict
        out (PORTC),a
        ld hl,0
        push hl
        push de
        exx
        pop de
        pop hl
        exx
        ld ix,HIGH+.tested-highcode
        jr ramtest
.tested:
        ld b,a
        ld a,ROM
        out (PORTC),a
        ld a,b
        ret
        include "../common/z80_ram.asm"
wipe:   ld a,SCREEN
        out (PORTC),a
        ld hl,0
        ld de,1
        ld bc,$3FFF
        ld (hl),0
        ldir
        jr back
draw:   ld a,SCREEN             ; eight bytes from HL, one below the other from DE
        out (PORTC),a
        ld b,8
.line:  ld a,(hl)
        inc hl
        ld (de),a
        push hl
        ld hl,80
        add hl,de
        ex de,hl
        pop hl
        djnz .line
back:   ld a,ROM
        out (PORTC),a
        ret
pattern:                        ; the last 24 lines: each its number
        ld a,SCREEN
        out (PORTC),a
        ld hl,176*80
        ld c,24
.line:  ld b,80
.byte:  ld a,c
        xor b
        ld (hl),a
        inc hl
        djnz .byte
        dec c
        jr nz,.line
        jr back
highend:
        include "../common/z80_print.asm"
letters: font 8

t_title: db "TEST ROM - BONDWELL 2",10,"RAM ",0
t_low:  db 10,"LOW RAM ",0
t_picture: db 10,"PICTURE ",0
t_lcd:  db 10,"LCD ",0
t_timer: db 10,"TIMER ",0
t_serial: db 10,"SERIAL ",0
t_disk: db 10,"DISK ",0
t_printer: db 10,"PRINTER ",0
t_line: db "A LINE FOR THE PRINTER",13,10,0
t_keys: db 10,"KEYS ",0
        ds $1000-$,$FF
