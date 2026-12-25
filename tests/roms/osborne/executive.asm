; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Osborne Executive: 8K in the place of its ROM, with the letters that it writes into the
; characters' memory. It tests the RAM in its banks and the picture's, counts pictures by a 6821's interrupt and by the
; machine's own counter, measures the timer, prints by the serial chip and by the other 6821, tries the disk controller, shows
; the attributes, sounds the speaker, and then writes each key's line and bit.
        cpu z80
BANKS   equ $00                 ; the first 6821's port A: bit 0 the second bank, 6 the picture, 7 the ROM; its control
DRIVES  equ $02                 ; port B: bit 3 low is the speaker; its control
TIMER   equ $04
FDC     equ $08
SIOA    equ $0C
SIOB    equ $0E                 ; the printer
PRINT   equ $10                 ; the second 6821: a Centronics port's data, and its control
STROBE  equ $12
KEYS    equ $14                 ; the lines are the upper address bits
PICTURES equ $18
SCREEN  equ $C000
LOOKS   equ $D000
WIDTH   equ 128
WRAP    equ 72
CELLS   equ $C00
HIGH    equ $F800
VARS    equ $F000
CURSOR  equ VARS
COLUMN  equ VARS+2
TICKS   equ VARS+3              ; and a byte
LINES   equ 8
HELD    equ VARS+16
STACK   equ $F700

        org $0000
        di
        ld hl,$F000             ; which every bank has
        ld de,$1000
        exx
        ld hl,$F000
        ld de,$1000
        ld ix,.high
        jp ramtest
.high:  ld sp,STACK
        push af
        jp start
        ds $38-$,0
        jp tick

start:  ld a,$04                ; what port A gives first: the ROM goes when that is 0
        out (BANKS+1),a
        ld a,$C0
        out (BANKS),a
        xor a                   ; the 6821s' directions
        out (BANKS+1),a
        out (DRIVES+1),a
        ld a,$FF
        out (BANKS),a
        ld a,$0F
        out (DRIVES),a
        ld a,$04
        out (BANKS+1),a
        out (DRIVES+1),a
        ld a,$08
        out (DRIVES),a
        ld hl,lowcode
        ld de,HIGH
        ld bc,lowend-lowcode
        ldir

        ld hl,$2000             ; RAM of the ROM's own, and the picture's: attributes, and then the characters
        ld de,$2000
        call test
        push af
        ld hl,LOOKS
        ld de,$1000
        call test
        push af
        ld hl,LOOKS
        ld de,LOOKS+1
        ld bc,$FFF
        ld (hl),0
        ldir
        ld hl,SCREEN
        ld de,$1000
        call test
        push af
        ld a,$00                ; each bank without anything over it
        call HIGH
        push af
        ld a,$01
        call HIGH
        push af

        ld hl,letters           ; the second set is two lines lower
        ld de,$200
        ld bc,$400
        ldir
        ld hl,letters
        ld de,$A02
        ld bc,$3FE
        ldir
        ld a,(LOOKS)
        ld a,(SCREEN)           ; its attribute is what the next written get
        call clear
        ld hl,t_title
        call print
        ld ix,0
        add ix,sp
        ld a,(ix+11)
        call verdict
        ld hl,t_own
        call print
        ld a,(ix+9)
        call verdict
        ld hl,t_picture
        call print
        ld a,(ix+7)
        call verdict
        ld a,' '
        call putc
        ld a,(ix+5)
        call verdict
        ld hl,t_banks
        call print
        ld a,(ix+3)
        call verdict
        ld a,' '
        call putc
        ld a,(ix+1)
        call verdict

; ---- the picture's end: an interrupt, and a counter of its own ----
        ld hl,t_loops
        call print
        ld a,$07
        out (DRIVES+1),a
        im 1
        ei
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
        ld a,' '
        call putc
        in a,(PICTURES)
        ld b,a
        ld a,(TICKS)
        ld c,a
        halt
        in a,(PICTURES)
        sub b
        call hex
        ld a,(TICKS)
        sub c
        call hex

; ---- the timer: how far counter 0 goes in 1000 loops of 24 cycles ----
        ld hl,t_timer
        call print
        di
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
        ei
        call hexword

; ---- a line for the serial printer, and one for a Centronics printer ----
        ld a,$76
        out (TIMER+3),a
        ld a,2
        out (TIMER+1),a
        xor a
        out (TIMER+1),a
        ld hl,siosetup
        ld bc,(sioend-siosetup)*256+SIOB+1
        otir
        ld hl,t_serial
        call print
        in a,(SIOB+1)
        call hex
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
        xor a
        out (PRINT+1),a
        out (STROBE+1),a
        ld a,$FF
        out (PRINT),a
        ld a,$A0
        out (STROBE),a
        ld a,$04
        out (PRINT+1),a
        out (STROBE+1),a
        ld hl,t_line2
.print2:
        ld a,(hl)
        or a
        jr z,.printed2
        cpl
        out (PRINT),a
        xor a
        out (STROBE),a
        ld a,$20
        out (STROBE),a
        inc hl
        jr .print2
.printed2:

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

; ---- how it looks: an F0 in the text has an attribute after it, which is written somewhere and read with its
; character ----
        ld hl,t_looks
.look:  ld a,(hl)
        inc hl
        or a
        jr z,.looked
        cp $F0
        jr z,.other
        call putc
        jr .look
.other: ld a,(hl)
        inc hl
        ld (LOOKS+$FFF),a
        ld a,(SCREEN+$FFF)
        jr .look
.looked:
        ld e,40                 ; the speaker, 40 times each way
.speak: xor a
        out (DRIVES),a
        call wait
        ld a,$08
        out (DRIVES),a
        call wait
        dec e
        jr nz,.speak
        ld hl,t_keys
        call print
        jp matrix

readline:
        push bc
        ld b,1
        inc c
.shift: dec c
        jr z,.there
        sla b
        jr .shift
.there: ld c,KEYS
        in a,(c)
        pop bc
        ret

wait:   ld bc,300
.wait:  dec bc
        ld a,b
        or c
        jr nz,.wait
        ret

; DE bytes from HL. A: the verdict
test:   push hl
        push de
        exx
        pop de
        pop hl
        ld ix,.tested
        jp ramtest
.tested:
        ret

tick:   push af
        in a,(DRIVES)           ; ends the interrupt
        ld a,(TICKS)
        inc a
        ld (TICKS),a
        pop af
        ei
        reti

siosetup:
        db $18, 4,$44, 5,$68, 1,$00
sioend:

; Copied to HIGH: a bank from its first byte to the shared 4K. A: what goes to the 6821; then the verdict.
lowcode:
        out (BANKS),a
        ld hl,0
        ld de,$F000
        exx
        ld hl,0
        ld de,$F000
        ld ix,HIGH+lowback-lowcode
        jr ramtest
lowback:
        ld b,a
        ld a,$C0
        out (BANKS),a
        ld a,b
        ret
        include "../common/z80_ram.asm"
lowend:
        include "../common/z80_print.asm"
        include "../common/z80_cells.asm"
        include "../common/z80_matrix.asm"
letters: font 16

t_title: db "TEST ROM - OSBORNE EXECUTIVE",10,"RAM ",0
t_own:  db 10,"THE ROM'S RAM ",0
t_picture: db 10,"PICTURE ",0
t_banks: db 10,"BANKS ",0
t_loops: db 10,"LOOPS ",0
t_timer: db 10,"TIMER ",0
t_serial: db 10,"SERIAL ",0
t_line: db "A LINE FOR THE SERIAL PRINTER",13,10,0
t_line2: db "A LINE FOR THE OTHER PRINTER",13,10,0
t_disk: db 10,"DISK ",0
t_looks: db 10,"DIM ",$F0,$80,"BRIGHT",$F0,0,' ',$F0,$40,"UNDERLINED",$F0,0,' ',$F0,$20,"BLINKING",$F0,0,' ',$F0,$10,"OTHER LETTERS",$F0,0,' '
        db 'R'+128,'E'+128,'V'+128,'E'+128,'R'+128,'S'+128,'E'+128,'D'+128,10,0
t_keys: db 10,"KEYS ",0
        ds $2000-$,$FF
