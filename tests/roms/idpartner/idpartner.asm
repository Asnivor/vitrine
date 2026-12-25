; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Iskra Delta Partner: 2K in the place of the start-up ROM, and behind it the letters for the
; two character ROMs. The ROM can be switched out but not in again, so it goes on from a copy of itself in the RAM. It tests the
; RAM in its banks and the text's memory, counts pictures by the text controller's interrupt, reads the clock, lets the
; DMA controller copy, prints, times the drives' motors by two timers, asks both disk controllers how they are, shows
; the attributes, a character of its own and the graphics, and then writes what the keyboard sends.
        cpu z80
HARDDISK equ $10                ; the lines of its card
GDP     equ $20                 ; the EF9367
PIOA    equ $30                 ; its data, and its commands: how the graphics show
PIOB    equ $32                 ; and how the text does
LETTER  equ $34
LOOK    equ $35
SCROLL  equ $36
AVDC    equ $38                 ; the SCN2674: its registers,
ORDER   equ $39                 ; and its commands
START   equ $3A
CURSOR  equ $3C
ROMOUT  equ $80
BANK1   equ $88
BANK2   equ $90
MOTORS  equ $98
CLOCK   equ $A0
DMA     equ $C0
TIMER   equ $C8
SIOA    equ $D8                 ; the keyboard, and its commands
SIOB    equ $DA                 ; a printer
DISKVECTOR equ $E8
FDC     equ $F0
HIGH    equ $C000
COPY    equ $C800               ; the ROM
VECTORS equ $F000
ROW     equ $F100
COLUMN  equ $F102
ATTRIBUTE equ $F103
TICKS   equ $F104
FAULT   equ $F105
FAULT2  equ $F106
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
        push af
        ld hl,0
        ld de,COPY
        ld bc,$800
        ldir
        ld hl,lowcode
        ld de,HIGH
        ld bc,lowend-lowcode
        ldir
        jp HIGH                 ; and back to .low, in the RAM
low:

; ---- the graphics card: its PIO, and the text's 26 rows of 80 ----
        ld hl,cardsetup
.card:  ld c,(hl)
        inc hl
        ld a,c
        or a
        jr z,.set
        ld a,(hl)
        inc hl
        out (c),a
        jr .card
.set:   ld (ATTRIBUTE),a
        ld (COLUMN),a
        ld l,a
        ld h,a
        ld (ROW),hl
        ld a,$20                ; a space in every cell, up to the pointer
        out (LETTER),a
        xor a
        out (LOOK),a
        ld a,$BB
        out (ORDER),a
        call ready
        ld a,$3D                ; the picture and the cursor
        out (ORDER),a

        ld hl,t_title
        call print
        pop af
        call verdict
        ld hl,t_banks
        call print
        ld a,(FAULT)
        call verdict
        ld a,' '
        call putc
        ld a,(FAULT2)
        call verdict

; ---- the text's memory, by the latch between it and the CPU: 256 cells behind the picture ----
        ld hl,t_text
        call print
        ld de,$C00
        call place
        ld b,0
.fill:  ld a,b
        xor $5A
        out (LETTER),a
        ld a,b
        out (LOOK),a
        ld a,$AB
        call order
        djnz .fill
        ld de,$C00
        call place
        ld c,0
.check: ld a,$AD
        call order
        in a,(LETTER)
        xor $5A
        cp b
        jr nz,.wrong
        in a,(LOOK)
        cp b
        jr z,.right
.wrong: ld c,1
.right: djnz .check
        ld a,c
        call verdict

; ---- the picture's end interrupts by the card's PIO ----
        ld hl,tick
        ld (VECTORS+16),hl
        ld hl,diskint           ; the drives have been ready since the reset
        ld (VECTORS+18),hl
        ld a,18
        out (DISKVECTOR),a
        ld a,VECTORS/256
        ld i,a
        im 2
        ld a,16
        out (PIOB+1),a
        ld a,$87
        out (PIOB+1),a
        ld a,$5F                ; what was before, and the vertical blanking from now on
        out (ORDER),a
        ld a,$70
        out (ORDER),a
        ei
        ld hl,t_loops
        call print
        ld de,TICKS
        ld a,(de)
.edge:  ld b,a
        ld a,(de)
        cp b
        jr z,.edge
        ld b,a
        ld hl,0
.count: inc hl                  ; loops of 29 cycles in a picture
        ld a,(de)
        cp b
        jr z,.count
        call hexword

        ld hl,t_clock
        call print
        ld bc,5*256+CLOCK+7     ; the month, the day, its number in the week, hours and minutes
.clock: in a,(c)
        call hex
        dec c
        djnz .clock

; ---- the DMA controller copies this ROM's first half ----
        ld hl,t_dma
        call print
        ld hl,dmasetup
        ld bc,(dmaend-dmasetup)*256+DMA
        otir
        ld hl,0
        ld de,$8000
        ld bc,$400
.same:  ld a,(de)
        cp (hl)
        jr nz,.differs
        inc de
        inc hl
        dec bc
        ld a,b
        or c
        jr nz,.same
.differs:
        call verdict_z

; ---- the serial ports ----
        ld hl,siosetup
        ld bc,(sioend-siosetup)*256+SIOA+1
        otir
        ld hl,siosetup
        ld bc,(sioend-siosetup)*256+SIOB+1
        otir
        ld hl,t_printer
        call print
        ld a,$10
        out (SIOB+1),a
        in a,(SIOB+1)
        and $28                 ; is there one?
        push af
        call hex
        pop af
        jr z,.printed
        ld hl,t_line
.print: ld a,(hl)
        or a
        jr z,.printed
        out (SIOB),a
.sent:  in a,(SIOB+1)
        and 4
        jr z,.sent
        inc hl
        jr .print
.printed:

; ---- the motors: 1760 Hz by 176 and by 5 is half a second ----
        ld hl,t_motors
        call print
        ld a,$45
        out (TIMER),a
        ld a,176
        out (TIMER),a
        ld a,$45
        out (TIMER+1),a
        ld a,5
        out (TIMER+1),a
        ld a,(TICKS)
        ld b,a
        out (MOTORS),a
.turn:  in a,(MOTORS)
        rra
        jr c,.turn
        ld a,(TICKS)
        sub b
        call hex
        ld a,3
        out (TIMER+1),a

; ---- the disk controllers ----
        ld hl,t_disk
        call print
        ld a,4
        call fdcout
        xor a
        call fdcout
        call fdcin
        call hex
        ld a,' '
        call putc
        in a,(HARDDISK)
        call hex
        ld a,1
        out (HARDDISK),a
        in a,(HARDDISK)
        call hex
        xor a
        out (HARDDISK),a

; ---- a character of our own, 0 of the second memory ----
        ld de,$2000
        call place
        ld b,16
.own:   ld a,b
        add a,a
        add a,a
        xor b
        out (LETTER),a
        ld a,$AB
        call order
        djnz .own

        ld hl,t_looks
.look:  ld a,(hl)
        inc hl
        cp $FF
        jr z,.looked
        cp $FE
        jr nz,.plain
        ld a,(hl)
        inc hl
        ld (ATTRIBUTE),a
        jr .look
.plain: call putc
        jr .look
.looked:

; ---- the graphics: commands and their registers, as pairs ----
        call drawn
        ld hl,picture
.draw:  ld c,(hl)
        inc hl
        ld a,c
        or a
        jr z,.fan
        ld a,(hl)
        inc hl
        out (c),a
        ld a,c
        cp GDP
        call z,drawn
        jr .draw
.fan:   ld b,12                 ; lines from the corner
.ray:   ld a,2
        out (GDP+8),a
        xor a
        out (GDP+9),a
        ld a,40
        out (GDP+11),a
        ld a,250
        out (GDP+5),a
        ld a,b
        add a,a
        add a,a
        add a,a
        out (GDP+7),a
        ld a,b
        and 3
        out (GDP+2),a           ; whole, or of dots and dashes
        ld a,$11
        out (GDP),a
        call drawn
        djnz .ray

        ld hl,t_keys
        call print
        ld a,2                  ; the keyboard's beeper
        out (SIOA),a

key:    in a,(SIOA+1)
        rra
        jr nc,key
        in a,(SIOA)
        call hex
        jr key

drawn:  in a,(GDP)
        and 4
        jr z,drawn
        ret

diskint:
        push af
        ld a,8
        call fdcout
        call fdcin
        call fdcin
        pop af
        ei
        reti
tick:   push af
        ld a,$50
        out (ORDER),a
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

order:  out (ORDER),a
ready:  in a,(ORDER)
        and $20
        jr z,ready
        ret
place:  ld a,e
        out (CURSOR),a
        ld a,d
        out (CURSOR+1),a
        ret

putc:   push de
        push hl
        ld hl,(ROW)             ; the row's first cell
        ld de,(COLUMN)
        ld d,0
        cp 10
        jr z,.line
        push af
        add hl,de
        ex de,hl
        call place
        pop af
        out (LETTER),a
        ld a,(ATTRIBUTE)
        out (LOOK),a
        ld a,$AB
        call order
        ld a,(COLUMN)
        inc a
        cp 72
        jr nz,.kept
        ld hl,(ROW)
.line:  ld de,80
        add hl,de
        ld (ROW),hl
        xor a
.kept:  ld (COLUMN),a
        pop hl
        pop de
        ret

cardsetup:
        db PIOA+1,$0F, PIOB+1,$0F, PIOA,$18, PIOB,$65, SCROLL,0
        db ORDER,0, ORDER,0, START,0, START+1,0, ORDER,$10
        db AVDC,$D0, AVDC,$2F, AVDC,$0D, AVDC,$05, AVDC,$99, AVDC,$4F, AVDC,$0A, AVDC,$EA, AVDC,$00, AVDC,$30
        db AVDC,$FF, AVDC,$07, CURSOR,0, CURSOR+1,0, 0
dmasetup:
        db $C3, $7D,$00,$00,$FF,$03, $14, $10, $AD,$00,$80, $82, $CF, $B3, $87
dmaend:
siosetup:
        db $18, 4,$44, 3,$C1, 5,$68
sioend:
picture:
        db GDP,7, GDP+1,3, GDP+3,$42, GDP+8,0, GDP+9,60, GDP+11,90
        db GDP,'G', GDP,'R', GDP,'A', GDP,'P', GDP,'H', GDP,'I', GDP,'C', GDP,'S'
        db GDP+2,4, GDP+3,$22, GDP+9,60, GDP+11,40, GDP,'T', GDP,'I', GDP,'L', GDP,'T', GDP,'E', GDP,'D', GDP+2,0
        db 0

; Copied to HIGH: the ROM goes, both banks are tested, and the ROM's copy takes its place.
lowcode:
        out (ROMOUT),a
        ld c,BANK1
.bank:  out (c),a
        ld hl,0
        ld de,$C000
        exx
        ld hl,0
        ld de,$C000
        exx
        push bc
        ld ix,HIGH+.tested-lowcode
        jr ramtest
.tested:
        exx
        pop bc
        ld hl,FAULT2
        bit 4,c                 ; the second bank
        jr nz,.second
        dec hl
.second:
        ld (hl),a
        ld a,c
        ld c,BANK2
        cp c
        jr nz,.bank
        out (BANK1),a
        ld hl,COPY
        ld de,0
        ld bc,$800
        ldir
        jp low
        include "../common/z80_ram.asm"
lowend:
        include "../common/z80_print.asm"
verdict_z:
        ld a,0
        jr z,.good
        inc a
.good:  jp verdict

t_title: db "TEST ROM - PARTNER",10,"RAM ",0
t_banks: db 10,"BANKS ",0
t_text: db 10,"TEXT ",0
t_loops: db 10,"LOOPS ",0
t_clock: db 10,"CLOCK ",0
t_dma:  db 10,"DMA ",0
t_printer: db 10,"PRINTER ",0
t_motors: db 10,"MOTORS ",0
t_disk: db 10,"DISKS ",0
t_line: db "A LINE FOR THE PRINTER",13,10,0
t_looks: db 10,$FE,$10,"BRIGHT",$FE,0,' ',$FE,$20,"REVERSED",$FE,0,' ',$FE,$02,"UNDERLINED",$FE,0,' ',$FE,$01,"BLINKING",$FE,0,' '
        db $FE,$40,"GREY",$FE,0,' ',$FE,$04,0,0,0,$FE,0,$FF
t_keys: db 10,10,"KEYS ",0
        ds $800-$,$FF

; ---- the text's character ROM: 256 of 16 lines, of which 11 show, the first dot the lowest bit ----
        ds $200,0
        font 16, mirror
        ds $200,0
        ds $200,0
        font 16, mirror
        ds $200,0
; ---- the graphics chip's: 96 of 40 bits ----
        font 5, packed
        ds 160,0
