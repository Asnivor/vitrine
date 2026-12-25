; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the RC702 and RC703 Piccolo: 2K in the place of any of the start-up ROMs, with the letters for the
; two character ROMs behind it. Only a reset brings the ROM back once it is away, so the ROM is copied into the RAM and goes on
; there. It tests the RAM; sets up the 8275 and the two channels of the Am9517 that feed it; counts pictures by the
; timers' interrupt; sends by the serial chip; asks the disk controller for what it knows of an empty drive; rings the
; bell; shows the 8275's attributes; and then writes the code of each key.
        cpu z80
CRTC    equ $00
FDC     equ $04
SIO     equ $08                 ; A and B, then their commands
CTC     equ $0C
PIO     equ $10
SWITCHES equ $14                ; and the drives' motors
ROM_OUT equ $18
BELL    equ $1C
DMA     equ $F0
SCREEN  equ $F000
WIDTH   equ 80
WRAP    equ 72
CELLS   equ 2000
COPY    equ $E000               ; of the ROM, while the RAM behind it is tested
VARS    equ $FE00
CURSOR  equ VARS
COLUMN  equ VARS+2
FAULT   equ VARS+3
TICKS   equ VARS+4
VECTORS equ $FD00
STACK   equ $FF00

        org $0000
        di
        ld hl,$C000
        ld de,$4000
        exx
        ld hl,$C000
        ld de,$4000
        ld ix,.high
        jp ramtest
.high:  ld sp,STACK
        ld (FAULT),a
        ld hl,0
        ld de,COPY
        ld bc,$800
        ldir
        jp COPY+.away
.away:  out (ROM_OUT),a
        ld hl,0
        ld de,$C000
        exx
        ld hl,0
        ld de,$C000
        ld ix,COPY+.low
        jp COPY+ramtest
.low:   ld hl,COPY
        ld de,0
        ld bc,$800
        ldir
        jp .back
.back:  ld hl,FAULT
        or (hl)
        ld (hl),a
        call clear

; ---- the picture: 80 columns by 25 rows of 11 lines, by the second channel's DMA ----
        out (DMA+13),a          ; clears the controller
        ld a,$20
        out (DMA+8),a
        ld a,$5A                ; reads the RAM, and from the start again at the end
        out (DMA+11),a
        ld a,$5B
        out (DMA+11),a
        ld bc,2*256+DMA+4
        out (DMA+12),a
.channel:
        ld a,SCREEN%256
        out (c),a
        ld a,SCREEN/256
        out (c),a
        inc c
        ld a,(CELLS-1)%256
        out (c),a
        ld a,(CELLS-1)/256
        out (c),a
        inc c
        djnz .channel
        ld a,$02
        out (DMA+10),a
        ld a,$03
        out (DMA+10),a
        xor a
        out (CRTC+1),a
        ld hl,shape
        ld bc,4*256+CRTC
        otir
        ld a,$23                ; on, with its interrupt
        out (CRTC+1),a

        ld hl,t_title
        call print
        in a,(SWITCHES)
        ld hl,t_mini
        rla
        jr c,.name
        ld hl,t_maxi
.name:  call print
        ld a,(FAULT)
        call verdict

; ---- the picture's interrupt, through the timers ----
        ld hl,tick
        ld (VECTORS+4),hl
        ld a,VECTORS/256
        ld i,a
        im 2
        xor a
        ld (TICKS),a
        out (CTC),a             ; the vectors' low half
        ld a,$D7                ; counts one rising edge, and interrupts
        out (CTC+2),a
        ld a,1
        out (CTC+2),a
        ld hl,t_loops
        call print
        ei
        ld de,TICKS
        ld a,(de)
.edge:  ld b,a
        ld a,(de)
        cp b
        jr z,.edge
        ld b,a
        ld hl,0
.count: inc hl                  ; loops of 29 cycles in a picture, less what the DMA takes
        ld a,(de)
        cp b
        jr z,.count
        call hexword

; ---- the serial ports: 614.4 kHz by 4, and 16 clocks a bit ----
        ld a,$47
        out (CTC),a
        ld a,4
        out (CTC),a
        ld a,$47
        out (CTC+1),a
        ld a,4
        out (CTC+1),a
        ld hl,siosetup
        ld bc,(sioend-siosetup)*256+SIO+2
        otir
        ld hl,siosetup
        ld bc,(sioend-siosetup)*256+SIO+3
        otir
        ld hl,t_serial
        call print
        ld a,'S'
        out (SIO),a
        ld hl,0
.sent:  inc hl
        ld a,1
        out (SIO+2),a
        in a,(SIO+2)
        rra                     ; all sent
        jr nc,.sent
        call hexword
        ld hl,t_line
.print: ld a,(hl)
        or a
        jr z,.printed
        out (SIO+1),a
.wait:  in a,(SIO+3)
        and 4
        jr z,.wait
        inc hl
        jr .print
.printed:

; ---- the disk controller: a recalibration of the first drive, with nothing in it ----
        ld hl,t_disk
        call print
        ld a,1
        out (SWITCHES),a
        ld a,3                  ; specify
        call fdcout
        ld a,$4F
        call fdcout
        ld a,$20
        call fdcout
        ld a,4                  ; what is the drive's state?
        call fdcout
        xor a
        call fdcout
        call fdcin
        call hex
        ld a,7
        call fdcout
        xor a
        call fdcout
        ld b,150                ; pictures: longer than its 77 steps take
.steps: halt
        djnz .steps
        ld a,8
        call fdcout
        call fdcin
        call hex
        call fdcin
        call hex
        xor a
        out (SWITCHES),a

        ld hl,t_bell
        call print
        out (BELL),a

; ---- the 8275's attributes ----
        ld hl,t_looks
.look:  ld a,(hl)
        inc hl
        cp $FF
        jr z,.looks
        call putc
        jr .look
.looks: ld hl,t_keys
        call print

; ---- the keyboard, by the PIO's interrupt ----
        ld hl,keyed
        ld (VECTORS+16),hl
        ld a,16
        out (PIO+2),a
        ld a,$4F                ; it takes bytes
        out (PIO+2),a
        in a,(PIO)
        ld a,$83
        out (PIO+2),a
.key:   halt
        jr .key
keyed:  push af
        in a,(PIO)
        call hex
        pop af
        ei
        reti

tick:   push af
        in a,(CRTC+1)           ; which lets its line go
        ld a,(TICKS)
        inc a
        ld (TICKS),a
        pop af
        ei
        reti

fdcout: push af
.wait:  in a,(FDC)
        and $C0
        cp $80
        jr nz,.wait
        pop af
        out (FDC+1),a
        ret
fdcin:  in a,(FDC)
        and $C0
        cp $C0
        jr nz,fdcin
        in a,(FDC+1)
        ret

shape:  db $4F, $98, $9A, $5D   ; 80; 25 rows and 3 of retrace; 11 lines; hidden attributes, and 28 of retrace
siosetup:
        db $18, 4,$44, 5,$68, 1,$00
sioend:
        include "../common/z80_ram.asm"
        include "../common/z80_print.asm"
        include "../common/z80_cells.asm"

t_title: db "TEST ROM - PICCOLO WITH ",0
t_mini: db "5.25-INCH DRIVES",10,"RAM ",0
t_maxi: db "8-INCH DRIVES",10,"RAM ",0
t_loops: db 10,"LOOPS ",0
t_serial: db 10,"SERIAL ",0
t_disk: db 10,"DISK ",0
t_line: db "A LINE FOR THE PRINTER",13,10,0
t_bell: db 10,"BELL",10,0
t_looks: db $90,"INVERSE ",$A0,"UNDERLINED ",$82,"BLINKING ",$84,"OTHER ROM ",$80,"PLAIN",10,10,$FF
t_keys: db "KEYS ",0
        ds $800-$,$FF

; ---- the character ROMs: 128 characters of 16 lines, of which 11 show; the first dot is bit 0 ----
        ds $201,0
        font 16, mirror
        ds $1FF,0
        ds $201,$2A
        font 16, mirror, inverse
        ds $1FF,$2A
