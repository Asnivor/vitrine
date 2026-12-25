; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Visual 1050: 8K in the place of the Z80's start-up ROM. The picture is made by a processor of its
; own, with display.asm in its ROM. This one tests the RAM in its banks, waits for the other's word, counts pictures by the
; interrupt controller, is called back by the display, reads the clock, sends by the serial chip and to the printer, tries the
; disk controller, rings the bell, and then writes what the keyboard sends. TEXT in the RAM has the same as the picture.
        cpu z80
FROMDISPLAY equ $84
TODISPLAY equ $85
LINKED  equ $86
LINK    equ $87
KEYS    equ $88                 ; and its commands
SERIAL  equ $8C                 ; the same
DRIVES  equ $90
PRINT   equ $91
BOARD   equ $92
BOARDSET equ $93
FDC     equ $94
CLOCK   equ $9C
MASK    equ $9D
CLOCKLINES equ $9E
CLOCKSET equ $9F
SEENPICTURE equ $A0
SEENCALL equ $B0
LEVEL   equ $C0
BANK    equ $D0
HARDDISK equ $E1
HIGH    equ $C000
TEXT    equ $D000
VECTORS equ $E000
VARS    equ $E100
CURSOR  equ VARS
TICKS   equ VARS+2
CALLED  equ VARS+3
BANKS   equ VARS+4
STACK   equ $FF00

        org $0000
        di
        ld a,$A7                ; port A takes and port B gives, both by strobes
        out (LINK),a
        ld hl,$C000
        ld de,$4000
        exx
        ld hl,$C000
        ld de,$4000
        ld ix,.high
        jp ramtest
.high:  ld sp,STACK
        push af
        ld hl,lowcode
        ld de,HIGH
        ld bc,lowend-lowcode
        ldir
        call HIGH
        ld hl,TEXT
        ld (CURSOR),hl
        ld de,TEXT+1
        ld bc,$7FF
        ld (hl),' '
        ldir

.hello: in a,(LINKED)
        and $20
        jr z,.hello
        ld hl,t_title
        call print
        pop af
        call verdict
        ld hl,t_banks
        call print
        ld hl,BANKS
        ld b,3
.bank:  ld a,(hl)
        inc hl
        call verdict
        ld a,' '
        call putc
        djnz .bank
        ld hl,t_picture
        call print
        call taken
        call verdict

; ---- the clock, by the 8255 whose port B will be the interrupts' mask ----
        ld hl,t_clock
        call print
        ld d,12                 ; the years' tens, and down to the seconds
.digit: ld a,$81
        out (CLOCKSET),a
        ld a,d
        out (CLOCK),a
        ld a,$90
        out (CLOCKLINES),a      ; an address
        ld a,$80
        out (CLOCKLINES),a
        ld a,$91
        out (CLOCKSET),a
        ld a,$C0
        out (CLOCKLINES),a      ; and what it has
        in a,(CLOCK)
        and $0F
        push af
        xor a
        out (CLOCKLINES),a
        pop af
        call digit
        dec d
        jp p,.digit
        ld a,$81
        out (CLOCKSET),a

; ---- the interrupts: the picture's is the third and the display's the second ----
        ld hl,picture
        ld (VECTORS+$F6),hl
        ld hl,callback
        ld (VECTORS+$F4),hl
        ld a,VECTORS/256
        ld i,a
        im 2
        xor a
        ld (TICKS),a
        ld (CALLED),a
        ld a,$30
        out (MASK),a
        in a,(SEENPICTURE)
        in a,(SEENCALL)
        ld a,$10                ; every level
        out (LEVEL),a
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
.count: inc hl                  ; loops of 29 cycles in a picture
        ld a,(de)
        cp b
        jr z,.count
        call hexword
        ld hl,t_call
        call print
        ld a,5
        call send
.wait:  ld a,(CALLED)
        or a
        jr z,.wait
        call hex

; ---- the serial port, and the 8255 of the board ----
        ld a,$88
        out (BOARDSET),a
        ld a,$08                ; the fastest of its four clocks
        out (BOARD),a
        ld a,$FF
        out (DRIVES),a
        ld c,SERIAL+1
        call uart
        ld hl,t_serial
        call print
        di
        ld a,'S'
        out (SERIAL),a
        ld hl,0
.sent:  inc hl
        in a,(SERIAL+1)
        and 4
        jr z,.sent
        ei
        call hexword

        ld hl,t_printer
        call print
        in a,(BOARD)
        and $F0
        call hex
        ld hl,t_line
.print: ld a,(hl)
        or a
        jr z,.printed
        cpl
        out (PRINT),a
        ld a,$09
        out (BOARD),a
        ld a,$08
        out (BOARD),a
        inc hl
        jr .print
.printed:

; ---- the disk controller, and a hard disk's, which isn't there ----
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
        in a,(HARDDISK)
        call hex

; ---- how it looks, and the bell in the keyboard ----
        ld hl,t_looks
.look:  ld a,(hl)
        inc hl
        or a
        jr z,.looked
        cp 5
        jr nc,.plain
        call send
        jr .look
.plain: call putc
        jr .look
.looked:
        ld c,KEYS+1
        call uart
        ld a,$80
        out (KEYS),a
        ld hl,t_keys
        call print

key:    in a,(KEYS+1)
        and 2
        jr z,key
        in a,(KEYS)
        call hex
        jr key

digit:  add a,'0'
        jr putc
; An 8251, whose commands are at C
uart:   xor a
        out (c),a
        out (c),a
        out (c),a
        ld a,$40
        out (c),a
        ld a,$4F                ; 64 clocks a bit
        out (c),a
        ld a,$27
        out (c),a
        ret

; A at the cursor, by the display's processor, and in TEXT
putc:   push hl
        push af
        ld hl,(CURSOR)
        cp 10
        jr z,.kept
        ld (hl),a
.kept:  inc hl
        ld (CURSOR),hl
        pop af
        pop hl
send:   push af
.busy:  in a,(LINKED)
        and 2
        jr z,.busy
        pop af
        out (TODISPLAY),a
        ld a,$0F                ; PC7 high, and low
        out (LINK),a
        ld a,$0E
        out (LINK),a
        ret
taken:  in a,(FROMDISPLAY)
        push af
        ld a,$0D                ; PC6
        out (LINK),a
        ld a,$0C
        out (LINK),a
        pop af
        ret

picture:
        push af
        in a,(SEENPICTURE)
        ld a,(TICKS)
        inc a
        ld (TICKS),a
        jr again
callback:
        push af
        in a,(SEENCALL)
        call taken
        ld (CALLED),a
again:  ld a,$10
        out (LEVEL),a
        pop af
        ei
        ret

; Copied to HIGH: what lies below it in the first bank and the second, and 16K of the third.
lowcode:
        ld c,0
.bank:  ld a,c
        add a,a
        or 1                    ; the ROM away
        out (BANK),a
        ld hl,0
        ld de,$C000
        ld a,c
        cp 2
        jr nz,.whole
        ld de,$4000
.whole: push hl
        push de
        exx
        pop de
        pop hl
        exx
        push bc
        ld ix,HIGH+.tested-lowcode
        jr ramtest
.tested:
        exx
        pop bc
        ld hl,BANKS
        ld b,0
        add hl,bc
        ld (hl),a
        inc c
        ld a,c
        cp 3
        jr nz,.bank
        xor a
        out (BANK),a
        ret
        include "../common/z80_ram.asm"
lowend:
        include "../common/z80_print.asm"

t_title: db "TEST ROM - VISUAL 1050",10,"RAM ",0
t_banks: db 10,"BANKS ",0
t_picture: db 10,"PICTURE ",0
t_clock: db 10,"CLOCK ",0
t_loops: db 10,"LOOPS ",0
t_call: db 10,"CALL ",0
t_serial: db 10,"SERIAL ",0
t_printer: db 10,"PRINTER ",0
t_disk: db 10,"DISK ",0
t_line: db "A LINE FOR THE PRINTER",13,10,0
t_looks: db 10,"PLAIN ",3,"BOLD ",4,"BLINKING ",2,10,0
t_keys: db 10,"KEYS ",0
        ds $2000-$,$FF
