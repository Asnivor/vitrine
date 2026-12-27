; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Korvet: 8K at 0, and a byte in each of the two 8K behind it. What it writes:
;   line 0      the title
;   line 1      the RAM, tested before anything is written
;   line 2      the RAM under this ROM, where the program copies itself and goes on for a while; the ROMs behind this one
;   line 3      the three planes of the picture's four pages, and a byte written and read by its colour
;   line 4      the 8253: the counter with the serial port's clock in a wait, and the lines in thirty frames
;   line 5      interrupts: the loops between two frames, the frames in the motor's three seconds, and how many of the
;               eight came of themselves: frame, lines, transmitter, motor
;   line 6      the serial port: how long two characters take; the network's port
;   line 7      the disk controller
;   line 8      tones, and the tape's output
;   lines 10-13 the look-up table's sixteen colours: above without and below with a character's dots
;   line 15     the keyboard's lines and the stick
; Only instructions of the 8080, in the Z80's names.
        cpu z80
RAM_FIRST equ $20
RAM_END equ $F8
STACK   equ $9FF0
CURSOR  equ $9000
SECONDS equ $9002
COUNTS  equ $9008               ; the interrupts' eight
IDLE    equ $9010
SEEN    equ $9030
LOOK    equ $9050
ROWS    equ 12
KEYS_AT equ 15*256

; The memory maps used. All have this ROM or its copy at 0.
WORK    equ $14                 ; RAM from $2000, the keyboard and the devices from $F800
BARE    equ $1C                 ; the same without the ROM
ROMS    equ $40                 ; the same with 24K of ROM
DRAW    equ $34                 ; the picture at $4000, the devices at $FE00 and the registers at $FF00
; Each register has an address line, low for a write to it.
MAP     equ $FA7F
MAP_DRAW equ $FF7F
COLOUR  equ $FFBF
PALETTE equ $FAFB
KEYS    equ $F800
DEVICES equ $FB00
TIMER   equ DEVICES
STICK   equ DEVICES+$08
SERIAL  equ DEVICES+$10
DISK    equ DEVICES+$18
NETWORK equ DEVICES+$20
INTS    equ DEVICES+$28
PRINTER equ DEVICES+$30
MACHINE equ DEVICES+$38
MACHINE_DRAW equ $FE38
TEXT    equ $FC00
PLANES  equ $4000

        org 0
        ld a,WORK
        ld ($3A7F),a            ; the registers' place in the map after a reset
        jp start

; the interrupts' vectors, eight bytes each
        align 64
        push hl
        ld hl,COUNTS
        jp tick
        ds 1
        push hl
        ld hl,COUNTS+1
        jp tick
        ds 1
        push hl
        ld hl,COUNTS+2
        jp tick
        ds 1
        push hl
        ld hl,COUNTS+3
        jp tick
        ds 1
        push hl
        ld hl,COUNTS+4
        jp tick
        ds 1
        push hl
        ld hl,COUNTS+5
        jp tick
        ds 1
        push hl
        ld hl,COUNTS+6
        jp tick
        ds 1
        push hl
        ld hl,COUNTS+7
tick:   push af
        inc (hl)
        ld hl,INTS
        ld (hl),$20             ; the end of the interrupt
        pop af
        pop hl
        ei
        ret

start:
        include "../common/ram8080.asm"
        ld sp,STACK
        push bc
        ld a,$90                ; the machine's 8255: A in, B and C out
        ld (MACHINE+3),a
        ld a,$20                ; page 0, plain characters
        ld (MACHINE+2),a
        ld hl,TEXT
clear:
.next:  ld (hl),' '
        inc l
        jp nz,.next
        inc h
        jp nz,.next
        ld hl,palette
        ld b,16
.colour: ld a,(hl)
        inc hl
        ld (PALETTE),a
        dec b
        jp nz,.colour

        call say
        db 0,0,"VITRINE TEST ROM - KORVET",0
        call say
        db 0,1,"RAM TO ",0
        pop bc
        ld a,b
        call hex
        ld a,' '
        call putc
        ld a,c
        or a
        call verdict

        call say
        db 0,2,"RAM UNDER THE ROM ",0
        ld hl,0
.under: ld a,(hl)
        ld (hl),a
        inc hl
        ld a,h
        cp $20
        jp nz,.under
        ld a,BARE
        ld (MAP),a              ; from here on it is the copy
        ld h,$10                ; its second half is free
        ld b,$20
        call region
        ld a,WORK
        ld (MAP),a
        call verdict
        ld a,ROMS
        ld (MAP),a
        ld a,($2000)
        ld l,a
        ld a,($4000)
        ld h,a
        ld a,WORK
        ld (MAP),a
        push hl
        call say
        db 24,2,"THE OTHER ROMS ",0
        pop hl
        call hex4

        call say
        db 0,3,"PICTURE PAGES ",0
        call picture
        call verdict
        call say
        db 24,3,"BY COLOUR ",0
        call by_colour
        call verdict
        call bars
        ld c,3                  ; the other pages for a moment
.page:  ld a,c
        or $20
        ld (MACHINE+2),a
        ld a,10
        call pause
        dec c
        jp p,.page

        call say
        db 0,4,"TIMER ",0
        ld a,$74                ; counter 1, mode 2
        ld (TIMER+3),a
        ld a,$B4                ; counter 2, mode 2
        ld (TIMER+3),a
        xor a
        ld (TIMER+1),a
        ld (TIMER+1),a
        ld (TIMER+2),a
        ld (TIMER+2),a
        ld a,2
        call pause
        ld a,$40
        ld (TIMER+3),a
        ld a,(TIMER+1)
        ld l,a
        ld a,(TIMER+1)
        ld h,a
        call hex4
        ld a,' '
        call putc
        ld b,30
.frames: call frame
        dec b
        jp nz,.frames
        ld a,$80
        ld (TIMER+3),a
        ld a,(TIMER+2)
        ld l,a
        ld a,(TIMER+2)
        ld h,a
        call hex4

        call say
        db 0,6,"SERIAL PORT ",0
        call serial
        call say
        db 24,6,"NETWORK ",0
        ld hl,NETWORK+1
        call set_up
        ld a,(NETWORK+1)
        call hex

        call say
        db 0,5,"INTERRUPTS ",0
        call interrupts

        call say
        db 0,7,"DISK CONTROLLER ",0
        ld a,$55
        ld (DISK+1),a
        cpl
        ld (DISK+2),a
        ld a,(DISK+1)
        ld h,a
        ld a,(DISK+2)
        and h
        inc a
        ld hl,t_none
        jp z,.none
        dec a
        call verdict
        jp .sound
.none:  call print

.sound: call say
        db 0,8,"TONES",0
        call tones
        ld a,$2C                ; wide characters of the second set
        ld (MACHINE+2),a
        ld a,25
        call pause
        ld a,$20
        ld (MACHINE+2),a
        call say
        db 0,14,"DONE",0
        include "../common/keys8080.asm"

look:   ld de,KEYS+1            ; a line of keys has an address line of its own
        call .group
        ld de,KEYS+$101
        ld b,3
        call .lines
        ld a,(STICK+1)
        ld (hl),a
        inc hl
        ret
.group: ld b,8
.lines: ld a,(de)
        ld (hl),a
        inc hl
        ld a,e
        add a,a
        ld e,a
        dec b
        jp nz,.lines
        ret

; ---- the picture ----
; Z set if every bit of the four pages' three planes is good. It leaves page 0 empty.
picture: ld a,DRAW
        ld (MAP),a
        ld c,0                  ; the page, in the bits 6 and 7
.write: ld a,c
        or $20
        ld (MACHINE_DRAW+2),a
        ld b,$00                ; every plane, the dots off
        call fill_dots
        ld b,$0D                ; the first alone, the dots on
        call fill_pattern
        ld b,$0B
        call fill_pattern
        ld b,$07
        call fill_pattern
        ld a,c
        add a,$40
        ld c,a
        jp nz,.write
        ld d,0
.read:  ld a,c
        or $20
        ld (MACHINE_DRAW+2),a
        ld b,$1D                ; the planes to read are the bits 4 to 6
        call check
        ld b,$2B
        call check
        ld b,$47
        call check
        ld a,c
        add a,$40
        ld c,a
        jp nz,.read
        ld a,$20
        ld (MACHINE_DRAW+2),a
        ld b,0
        call fill_dots
        ld a,WORK
        ld (MAP_DRAW),a
        ld a,d
        or a
        ret

fill_dots:
        ld a,b
        ld (COLOUR),a
        ld hl,PLANES
.next:  ld (hl),$FF
        inc l
        jp nz,.next
        inc h
        jp p,.next
        ret

; the pattern: the address's bytes, the plane and the page mixed
fill_pattern:
        ld a,b
        ld (COLOUR),a
        and $0F
        or c
        ld b,a
        ld hl,PLANES
.next:  ld a,l
        xor h
        xor b
        ld (hl),a
        inc l
        jp nz,.next
        inc h
        jp p,.next
        ret

check:  ld a,b
        ld (COLOUR),a
        and $0F
        or c
        ld b,a
        ld hl,PLANES
.next:  ld a,l
        xor h
        xor b
        cp (hl)
        jp z,.good
        ld d,1
.good:  inc l
        jp nz,.next
        inc h
        jp p,.next
        ret

; Colour 5 on four dots, and then the four are asked for: they read 0.
by_colour:
        ld a,DRAW
        ld (MAP),a
        ld hl,PLANES
        ld a,$DA
        ld (COLOUR),a
        ld (hl),$F0
        ld a,(hl)
        ld b,a
        ld a,$80                ; colour 0 there again
        ld (COLOUR),a
        ld (hl),$FF
        ld a,(hl)
        or a
        ld c,a
        ld a,WORK
        ld (MAP_DRAW),a
        ld a,b
        sub $0F
        or c
        ret

; Eight columns of the planes' colours, 64 lines high, and under the lower half full characters
bars:   ld a,DRAW
        ld (MAP),a
        ld hl,PLANES+160*64
        ld c,64
.line:  ld b,0
.colour: ld a,b
        add a,a
        or $80
        ld (COLOUR),a
        ld (hl),$FF
        inc hl
        ld (hl),$FF
        inc hl
        ld (hl),$FF
        inc hl
        ld (hl),$FF
        inc hl
        inc b
        ld a,b
        cp 8
        jp nz,.colour
        ld de,32
        add hl,de
        dec c
        jp nz,.line
        ld a,WORK
        ld (MAP_DRAW),a
        ld a,$10                ; what is written now is in reverse
        ld (MACHINE+2),a
        ld hl,TEXT+12*64
        ld c,2
.row:   ld b,32
.cell:  ld (hl),' '
        inc hl
        dec b
        jp nz,.cell
        ld de,32
        add hl,de
        dec c
        jp nz,.row
        ld a,$20
        ld (MACHINE+2),a
        ret

palette: db $00,$11,$22,$33,$44,$55,$66,$77
        db $F8,$99,$AA,$BB,$CC,$DD,$EE,$8F

; ---- time ----
; waits for the end of the picture
frame:  ld a,(MACHINE)
        and 2
        jp nz,frame
.wait:  ld a,(MACHINE)
        and 2
        jp z,.wait
        ret

interrupts:
        di
        ld hl,COUNTS
        ld b,8
        xor a
.clear: ld (hl),a
        inc hl
        dec b
        jp nz,.clear
        ld a,$B4                ; a request every hundred lines
        ld (TIMER+3),a
        ld a,100
        ld (TIMER+2),a
        xor a
        ld (TIMER+2),a
        ld a,$52                ; one controller, edges, vectors of eight bytes from $0040
        ld (INTS),a
        xor a
        ld (INTS+1),a
        ld (INTS+1),a           ; all eight may come
        ei
        ld hl,COUNTS+4
        ld a,(hl)
.edge:  cp (hl)
        jp z,.edge
        ld a,(hl)
        ld de,0
.loop:  inc de
        cp (hl)
        jp z,.loop
        ex de,hl
        call hex4
        ld a,' '
        call putc
        ld a,'U'
        ld (SERIAL),a
        ld (SERIAL),a           ; the second waits for the first to go
        ld a,$20                ; the motor on: it stops of itself
        ld (MACHINE+1),a
        xor a
        ld (MACHINE+1),a
        ld (COUNTS+7),a
        ld (COUNTS+4),a
.motor: ld a,(COUNTS+7)
        or a
        jp z,.motor
        ld a,(COUNTS+4)
        call hex
        di
        ld a,$FF
        ld (INTS+1),a
        ld a,' '
        call putc
        ld hl,COUNTS
        ld b,8
.show:  ld a,(hl)
        inc hl
        call hex
        dec b
        jp nz,.show
        ret

; A frames, near enough
pause:  push bc
        push hl
        ld b,a
.next:  ld hl,1400
.wait:  dec hl
        ld a,h
        or l
        jp nz,.wait
        dec b
        jp nz,.next
        pop hl
        pop bc
        ret

; ---- the devices ----
serial: ld a,$76                ; 9600 baud, sixteen clocks a bit
        ld (TIMER+3),a
        ld a,13
        ld (TIMER+1),a
        xor a
        ld (TIMER+1),a
        ld hl,SERIAL+1
        call set_up
        call .send
        call .send
        ld de,0
.wait:  inc de
        ld a,d
        or a
        jp m,.end
        ld a,(SERIAL+1)
        and 4
        jp z,.wait
.end:   ex de,hl
        jp hex4
.send:  ld a,(SERIAL+1)
        and 1
        jp z,.send
        ld a,'U'
        ld (SERIAL),a
        ret

set_up: xor a
        ld (hl),a
        ld (hl),a
        ld (hl),a
        ld (hl),$40
        ld (hl),$4E
        ld (hl),$25
        ret

tones:  ld a,$80                ; the printer's 8255, all out
        ld (PRINTER+3),a
        ld a,$36
        ld (TIMER+3),a
        ld a,$0C                ; the sound on, the tape's motor off
        ld (PRINTER+2),a
        ld b,16                 ; the high half of the count: 490 Hz and up
.tone:  xor a
        ld (TIMER),a
        ld a,b
        ld (TIMER),a
        ld a,5
        call pause
        ld a,b
        sub 3
        ld b,a
        jp p,.tone
        ld b,0
.tape:  ld a,b
        and 2
        or 4                    ; the sound off
        ld (PRINTER+2),a
        ld a,40
.wait:  dec a
        jp nz,.wait
        dec b
        jp nz,.tape
        ret

t_none: db "NONE",0

putc:   push hl
        push de
        push af
        ld hl,(CURSOR)          ; TEXT + line * 64 + column
        ld a,h
        rrca
        rrca
        ld d,a
        and 3
        or hi(TEXT)
        ld h,a
        ld a,d
        and $C0
        or l
        ld l,a
        pop af
        ld (hl),a
        ld hl,CURSOR
        inc (hl)
        pop de
        pop hl
        ret

        include "../common/region8080.asm"
        include "../common/text8080.asm"
        include "../common/say8080.asm"
        align $2000
        db $22
        align $4000
        db $44
