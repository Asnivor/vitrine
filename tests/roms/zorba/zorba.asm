; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Zorba: 4K in the place of the start-up ROM, with the letters for the character ROM behind
; it. It tests the RAM, sets up the 8275 and the Z80 DMA that feeds it, measures the 8253, sends by the printer's 8251
; and takes the modem's interrupt, tries the disk controller with an empty drive, prints by the parallel port, beeps, shows
; the 8275's attributes, and then writes the code of each key.
        cpu z80
TIMER   equ $00
RAM_ALL equ $05                 ; the ROM away; the port before it brings it back
CRTC    equ $10
MODEM   equ $20
PRINTER equ $22
KEYS    equ $24
MASK    equ $26
DMA     equ $30
FDC     equ $40
PIA     equ $50
HIGH    equ $C000
SCREEN  equ $F000
WIDTH   equ 80
WRAP    equ 72
CELLS   equ 2000
VARS    equ $FE00
CURSOR  equ VARS
COLUMN  equ VARS+2
FAULT   equ VARS+3
TICKS   equ VARS+4
VECTORS equ $FD00
STACK   equ $FF00

        org $0000
        di
        out (4),a
        ld hl,$C000
        ld de,$4000
        exx
        ld hl,$C000
        ld de,$4000
        ld ix,.high
        jp ramtest
.high:  ld sp,STACK
        ld (FAULT),a
        ld hl,lowcode
        ld de,HIGH
        ld bc,lowend-lowcode
        ldir
        call HIGH
        ld hl,FAULT
        or (hl)
        ld (hl),a
        call clear

; ---- the picture: 80 columns by 25 rows of 11 lines, read from SCREEN again and again ----
        xor a
        out (CRTC+1),a
        ld hl,shape
        ld bc,4*256+CRTC
        otir
        ld hl,dmaprog
        ld bc,(dmaend-dmaprog)*256+DMA
        otir
        ld a,$23                ; on
        out (CRTC+1),a
        ld a,$C0                ; but without its interrupt
        out (CRTC+1),a
        in a,(CRTC+1)

; ---- the PIA: outputs; no drive, the motors off, the first side ----
        ld a,$00
        out (PIA+1),a
        out (PIA+3),a
        ld a,$FF
        out (PIA),a
        out (PIA+2),a
        ld a,$04
        out (PIA+1),a
        ld a,$7F
        out (PIA),a
        ld a,$3C                ; the strobe, high
        out (PIA+3),a

        ld hl,t_title
        call print
        ld a,(FAULT)
        call verdict

; ---- the timer: how far it goes in 1000 loops of 26 cycles ----
        ld hl,t_timer
        call print
        ld a,$B4                ; the keyboard's channel, by the word
        out (TIMER+3),a
        xor a
        out (TIMER+2),a
        out (TIMER+2),a
        ld bc,1000
.loop:  dec bc
        ld a,b
        or c
        jp nz,.loop
        ld a,$80
        out (TIMER+3),a
        in a,(TIMER+2)
        ld l,a
        in a,(TIMER+2)
        ld h,a
        ex de,hl
        ld hl,0
        or a
        sbc hl,de
        call hexword

; ---- the serial chips at 8 MHz by 52, and 16 clocks a bit ----
        ld hl,timers
        ld b,9
.timer: ld c,(hl)
        inc hl
        ld a,(hl)
        inc hl
        out (c),a
        djnz .timer
        ld hl,serials
        ld b,serialn
.chip:  ld c,(hl)
        inc hl
        ld a,(hl)
        inc hl
        out (c),a
        djnz .chip
        ld hl,t_serial
        call print
        ld a,'S'
        out (PRINTER),a
        ld hl,0
.sent:  inc hl
        in a,(PRINTER+1)
        and 4                   ; nothing left to send
        jr z,.sent
        call hexword

; ---- the modem's chip asks for an interrupt while it can take a character ----
        ld hl,t_ticks
        call print
        ld hl,tick
        ld (VECTORS+$88),hl
        ld a,VECTORS/256
        ld i,a
        im 2
        xor a
        ld (TICKS),a
        inc a
        out (MASK),a
        ei
.ticks: ld a,(TICKS)
        cp 10
        jr nz,.ticks
        di
        xor a
        out (MASK),a
        ld a,(TICKS)
        call hex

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
        ld a,$6E                ; the first drive and its motor
        out (PIA),a
        ld a,$0B
        out (FDC),a
        ld bc,0
.disk:  djnz .disk
        in a,(FDC)
        call hex
        ld a,$7F
        out (PIA),a

; ---- the parallel port and the beeper ----
        ld hl,t_line
.print: ld a,(hl)
        or a
        jr z,.printed
        out (PIA+2),a
        ld a,$34
        out (PIA+3),a
        ld a,$3C
        out (PIA+3),a
        inc hl
        jr .print
.printed:
        ld hl,t_beep
        call print
        ld a,$FF
        out (PIA),a
        ld bc,0
.beep:  djnz .beep
        dec c
        jr nz,.beep
        ld a,$7F
        out (PIA),a

; ---- the 8275's attributes: a code before the text, and one after it ----
        ld hl,t_looks
.look:  ld a,(hl)
        inc hl
        cp $FF
        jr z,.looks
        call putc
        jr .look
.looks: ld hl,t_keys
        call print

key:    in a,(KEYS+1)
        and 2
        jr z,key
        in a,(KEYS)
        call hex
        jr key

tick:   push af
        ld a,(TICKS)
        inc a
        ld (TICKS),a
        ld a,'M'                ; which holds the line down until it is sent
        out (MODEM),a
        pop af
        ei
        reti

shape:  db $4F, $58, $9A, $4E   ; 80; 25 rows and 2 of retrace; 11 lines; a steady underline, and 30 of retrace
dmaprog:
        db $C3,$C3,$C3,$C3,$C3,$C3
        db $7D                  ; from A to B
        dw SCREEN, CELLS-1
        db $14                  ; A: memory, upwards
        db $28                  ; B: a port that stays
        db $C5,CRTC             ; in bursts
        db $AA                  ; ready when high, and again from the start at the end
        db $CF,$87              ; load, and go
dmaend:
timers: db TIMER+3,$36, TIMER+3,$76, TIMER+3,$B6
        db TIMER,52, TIMER,0, TIMER+1,52, TIMER+1,0, TIMER+2,52, TIMER+2,0
serials: db MODEM+1,0, MODEM+1,0, MODEM+1,0, MODEM+1,$40, MODEM+1,$4E, MODEM+1,$27
        db PRINTER+1,0, PRINTER+1,0, PRINTER+1,0, PRINTER+1,$40, PRINTER+1,$4E, PRINTER+1,$27
        db KEYS+1,0, KEYS+1,0, KEYS+1,0, KEYS+1,$40, KEYS+1,$4E, KEYS+1,$27
serialn equ ($-serials)/2

; Copied to HIGH: the 48K below it with the ROM away. A: the verdict.
lowcode:
        out (RAM_ALL),a
        ld hl,0
        ld de,$C000
        exx
        ld hl,0
        ld de,$C000
        ld ix,HIGH+lowback-lowcode
        jr ramtest
lowback:
        out (4),a
        ret
        include "../common/z80_ram.asm"
lowend:
        include "../common/z80_print.asm"
        include "../common/z80_cells.asm"

t_title: db "TEST ROM - ZORBA",10,"RAM ",0
t_timer: db 10,"TIMER ",0
t_serial: db 10,"SERIAL ",0
t_ticks: db 10,"TICKS ",0
t_disk: db 10,"DISK ",0
t_line: db "A LINE FOR THE PRINTER",13,10,0
t_beep: db 10,"BEEP",10,0
t_looks: db $81,"BRIGHT ",$90,"INVERSE ",$A0,"UNDERLINED ",$82,"BLINKING ",$84,"OTHER ROM ",$80,"PLAIN",10,10,$FF
t_keys: db "KEYS ",0
        ds $1000-$,$FF

; ---- the character ROM: 256 characters of 16 lines, of which 11 show, the first and the last blank ----
        ds $201,0
        font 16
        ds $1FF,0
        ds $201,$AA             ; the other half, by an attribute
        font 16, inverse
        ds $1FF,$AA
