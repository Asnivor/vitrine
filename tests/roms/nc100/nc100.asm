; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Amstrad NC100, NC150 and NC200: 16K, which repeats through the machine's ROM. It draws:
;   line 0      the title, and which clock chip it found: that tells the NC200 from the others
;   line 1      the RAM: three pages of 16K where they are used, and page 40 through another quarter
;   line 2      how many pages there are, and loops counted between two scans of the keyboard, 10 ms
;   line 3      the memory card, written and read at its start and its end
;   line 4      the clock's seconds, the serial port's transmitter and the printer's answer
;   line 5      a tone on each channel and one on both
;   line 6      the NC200's drive, sent to track 0
;   line 7      the keyboard's ten lines in hexadecimal, every key of each since the start
; The On/Off button turns the machine off, and on again from the beginning.
        cpu z80
P_LCD   equ $00
P_BANK0 equ $10
P_BANK1 equ $11
P_BANK2 equ $12
P_BANK3 equ $13
P_CARD  equ $20
P_CTRL  equ $30
P_PRN   equ $40
P_TONE  equ $50
P_MASK  equ $60
P_POWER equ $70
P_IRQ   equ $90
P_CARDS equ $A0
P_KEYS  equ $B0
P_UART  equ $C0
P_CLOCK equ $D0
P_FDC   equ $E0

VAR     equ $4100
TICKS   equ VAR                 ; scans of the keyboard so far
CURSOR  equ VAR+2
NC200   equ VAR+4               ; 1 if it is one
IRQS    equ VAR+5               ; every other interrupt that came
SEEN    equ VAR+$10             ; the keys
COPY    equ $5000               ; the text on the screen, 64 to a line
SCREEN  equ $C000
RAM_FIRST equ $40
RAM_END equ 0

        org $0000
        di
        im 1
        xor a
        out (P_MASK),a
        jp start

        org $0038
        jp interrupt

        org $0066               ; the NC100's button
off:    xor a
        out (P_POWER),a
.wait:  jr .wait

interrupt:
        push af
        push bc
        push hl
        in a,(P_IRQ)            ; a clear bit for each source
        cpl
        ld b,a
        and $F7
        ld hl,IRQS
        or (hl)
        ld (hl),a
        ld a,b
        cpl
        out (P_IRQ),a           ; seen
        bit 3,b
        jr z,.done
        ld hl,(TICKS)
        inc hl
        ld (TICKS),hl
        call scan
.done:  bit 4,b                 ; the NC200's button
        jr z,.back
        ld a,(NC200)
        or a
        jp nz,off
.back:  pop hl
        pop bc
        pop af
        ei
        ret

; the ten lines, gathered in SEEN
scan:   ld hl,SEEN
        ld c,P_KEYS
.next:  in a,(c)
        or (hl)
        ld (hl),a
        inc hl
        inc c
        ld a,c
        cp P_KEYS+10
        jr nz,.next
        ret

start:  ld a,$41
        out (P_BANK1),a
        inc a
        out (P_BANK2),a
        inc a
        out (P_BANK3),a
        ld a,$C0
        out (P_LCD),a
        include "../common/ram8080.asm"
        ld sp,VAR
        push bc                 ; C = a fault, B = where the RAM ends
        ld hl,0
        ld (TICKS),hl
        ld hl,NC200
        ld b,$20
.vars:  ld (hl),0
        inc hl
        djnz .vars
        call clear_copy
        ld hl,SCREEN
.clear: ld (hl),0
        inc hl
        ld a,h
        or l
        jr nz,.clear

; ---- the clock chip: an MC146818 has a register's number at D0, and RAM from register 14 ----
        ld a,14
        out (P_CLOCK),a
        ld a,$5A
        out (P_CLOCK+1),a
        in a,(P_CLOCK+1)
        cp $5A
        jr nz,.tc8521
        ld a,1
        ld (NC200),a
        jr .chip
.tc8521: xor a                  ; those were the seconds of the other chip
        out (P_CLOCK),a
        out (P_CLOCK+1),a
.chip:  ld de,0
        ld hl,t_title
        call print_at
        ld a,(NC200)
        or a
        ld hl,t_nc100
        jr z,.name
        ld hl,t_nc200
.name:  call print

; ---- the RAM ----
        ld de,$0100
        ld hl,t_ram
        call print_at
        pop bc
        ld a,b
        call hex
        ld a,' '
        call putc
        ld a,c
        or a
        call verdict
        ld hl,t_page
        call print
        ld a,$40                ; page 40 where 42 was
        out (P_BANK2),a
        ld hl,$8000
        ld c,0
.fill40:  ld a,l
        xor h
        ld (hl),a
        inc hl
        ld a,h
        cp $C0
        jr nz,.fill40
        ld hl,$8000
.check40: ld a,l
        xor h
        cp (hl)
        jr z,.same40
        ld c,1
.same40:  inc hl
        ld a,h
        cp $C0
        jr nz,.check40
        ld a,c
        or a
        call verdict

; ---- pages 44 to 47 are 40 to 43 again in 64K ----
        ld a,1
        ld ($8000),a
        ld a,$44
        out (P_BANK2),a
        ld a,2
        ld ($8000),a
        ld a,$40
        out (P_BANK2),a
        ld de,$0200
        ld hl,t_pages
        call print_at
        ld a,($8000)
        cp 1
        ld a,4
        jr nz,.pages
        ld a,8
.pages: call hex

; ---- the keyboard's scan ----
        ld hl,t_loops
        call print
        xor a
        out (P_IRQ),a
        ld a,$3D                ; all but the transmitter and the disk's change
        out (P_MASK),a
        ei
        halt
        ld hl,(TICKS)
        ld b,l
        ld de,0
.loops: inc de                  ; 6+13+4+12 cycles
        ld a,(TICKS)
        cp b
        jr z,.loops
        ex de,hl
        call hex4

; ---- the card ----
        ld de,$0300
        ld hl,t_card
        call print_at
        in a,(P_CARDS)
        bit 7,a
        ld hl,t_none
        jr nz,.nocard
        bit 6,a
        ld hl,t_locked
        jr nz,.nocard
        ld a,$80
        out (P_BANK2),a
        ld a,$35
        ld ($8000),a
        ld a,$BF                ; its last page, whatever its size
        out (P_BANK2),a
        ld a,$C9
        ld ($BFFF),a
        ld a,($BFFF)
        cp $C9
        jr nz,.cardbad
        ld a,$80
        out (P_BANK2),a
        ld a,($8000)
        cp $35
.cardbad:
        call verdict
        jr .carddone
.nocard: call print
.carddone:

; ---- the clock's seconds, for a little more than one of them ----
        ld de,$0400
        ld hl,t_clock
        call print_at
        call seconds
        ld c,a
        ld b,105
.second: halt
        djnz .second
        call seconds
        cp c
        ld a,0
        jr nz,.goes
        inc a
.goes:  or a
        call verdict

; ---- the serial port: a letter at 9600 baud goes in 1 ms ----
        ld hl,t_serial
        call print
        ld a,$46                ; the strobe high, the clock on, 9600
        out (P_CTRL),a
        ld a,$4E                ; 8 bits, no parity, 1 stop bit, a sixteenth
        out (P_UART+1),a
        ld a,$37
        out (P_UART+1),a
        ld a,'V'
        out (P_UART),a
        halt
        halt
        in a,(P_UART+1)
        and $05
        cp $05
        call verdict

; ---- the printer acknowledges a character ----
        ld hl,t_printer
        call print
        ld a,'V'
        out (P_PRN),a
        xor a
        ld (IRQS),a
        ld a,$06
        out (P_CTRL),a
        ld a,$46
        out (P_CTRL),a
        halt
        ld b,$04                ; its bit, which the NC200 moved
        ld a,(NC200)
        or a
        jr z,.ack
        ld b,$01
.ack:   ld a,(IRQS)
        and b
        cp b
        call verdict

; ---- the tones: 614400 / 698 / 2 = 440 Hz, then 880, then both ----
        ld de,$0500
        ld hl,t_sound
        call print_at
        ld hl,698
        ld (VAR+$30),hl
        ld hl,$FFFF
        ld (VAR+$32),hl
        call tones
        ld hl,$FFFF
        ld (VAR+$30),hl
        ld hl,349
        ld (VAR+$32),hl
        call tones
        ld hl,698
        ld (VAR+$30),hl
        call tones
        ld hl,$FFFF
        ld (VAR+$30),hl
        ld (VAR+$32),hl
        call tones

; ---- the NC200's drive goes to track 0 and says so by an interrupt ----
        ld a,(NC200)
        or a
        jr z,.nodisk
        ld de,$0600
        ld hl,t_disk
        call print_at
        ld a,$82                ; the motor, on when bit 2 is clear
        out (P_CARD),a
        xor a
        ld (IRQS),a
        ld a,$07
        call fdc
        xor a
        call fdc
        ld c,4                  ; a drive that becomes ready or not has an interrupt of its own, C0
.again: ld b,250
.seek:  ld a,(IRQS)
        and $20
        jr nz,.there
        halt
        djnz .seek
.there: ld a,$08
        call fdc
        call fdc_read
        push af
        call fdc_read
        ld b,a
        pop af
        push af
        and $C0
        cp $C0
        jr nz,.sought
        dec c
        jr z,.sought
        pop af
        xor a
        ld (IRQS),a
        jr .again
.sought:
        ld a,$86
        out (P_CARD),a
        pop af
        call hex
        ld a,b
        call hex
.nodisk:
        ld de,$0700+40
        ld hl,t_done
        call print_at

; ---- the keyboard, for ever ----
keys:   halt
        ld hl,$0700
        ld (CURSOR),hl
        ld hl,SEEN
        ld b,10
.show:  ld a,(hl)
        inc hl
        call hex
        ld a,' '
        call putc
        djnz .show
        jr keys

; the seconds' last digit
seconds:
        ld a,(NC200)
        or a
        jr z,.small
        xor a
        out (P_CLOCK),a
        in a,(P_CLOCK+1)
        ret
.small: in a,(P_CLOCK)
        and 15
        ret

; the four registers from VAR+30, for a fifth of a second
tones:  ld hl,VAR+$30
        ld bc,$0400+P_TONE
.next:  ld a,(hl)
        out (c),a
        inc hl
        inc c
        djnz .next
        ld b,20
.wait:  halt
        djnz .wait
        ret

; a byte to the disk controller, and one from it
fdc:    push af
.ready: in a,(P_FDC)
        and $C0
        cp $80
        jr nz,.ready
        pop af
        out (P_FDC+1),a
        ret
fdc_read:
        in a,(P_FDC)
        and $C0
        cp $C0
        jr nz,fdc_read
        in a,(P_FDC+1)
        ret

; line D, column E: 64 bytes to a row of dots, 512 to a line
glyph:  ld a,d
        add a,a
        add a,hi(SCREEN)
        ld d,a
        ld b,8
.row:   ld a,(hl)
        inc hl
        ld (de),a
        ld a,e
        add a,64
        ld e,a
        jr nc,.page
        inc d
.page:  djnz .row
        ret

; HL's text at line D, column E
print_at:
        ld (CURSOR),de
        jp print

t_title: db "VITRINE TEST ROM - ",0
t_nc100: db "NC100",0
t_nc200: db "NC200",0
t_ram:  db "RAM FROM 40 TO ",0
t_page: db ", PAGE 40 ",0
t_pages: db "PAGES ",0
t_loops: db ", LOOPS IN 10 MS ",0
t_card: db "CARD ",0
t_none: db "NONE",0
t_locked: db "LOCKED",0
t_clock: db "CLOCK ",0
t_serial: db ", SERIAL ",0
t_printer: db ", PRINTER ",0
t_sound: db "SOUND: THREE TONES",0
t_disk: db "DISK AT TRACK 0 ",0
t_done: db "DONE",0

        include "../common/screen8080.asm"
        include "../common/text8080.asm"
        include "../common/font.asm"
