; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Super-80s, 4K: the first of the three sockets, and the other two have it as well. It tells the
; machines apart and tests the RAM, the colour board's or that of the 6845's picture, in its two banks; shows the characters of
; both sets and those of the program; plays the speaker with the picture on and off; and shows every key, which come by the PIO.
; On the 6845 machines it also reads and writes the disk that disk.py makes. Nothing in these machines tells a program the time.
        cpu z80
CRTC    equ $10
CONTROL equ $F0                 ; 0 the tape, 1 its motor off, 2 the picture or the bank, 3 the speaker, 4 the program's characters
PAGE    equ $F1                 ; the picture's page, and in bit 0 the set
SWITCHES equ $F2
DMA     equ $30                 ; the 6845 machines' disk board: a Z80 DMA
FDC     equ $38                 ; and a WD2793
SIGNALS equ $3E                 ; 0 its interrupt, 1 a byte is due
DRIVE   equ $3F
BUFFER  equ $1000
PIO     equ $F8                 ; A, its control, B, its control
VARS    equ $0100
KIND    equ VARS+8              ; 0 the first three, 1 the colour board, 2 the R, 3 the V
HELD    equ VARS+32
REPORT  equ $0200
STACK   equ $0800
SCREEN  equ $3C00               ; in the RAM; the 6845's is at F000
PITCH   equ 32
COLUMNS equ 32
ROWS    equ 16
LINES   equ 8

        org $C000
        di
        jp begin                ; from 0000, where the ROM is until the first instruction up here
begin:  ld a,$06
        out (CONTROL),a
        ld hl,$F000
        ld (hl),$5A
        ld a,(hl)
        cp $5A
        ld c,0
        jr nz,.known
        ld a,15                 ; is there a 6845?
        out (CRTC),a
        ld a,$2A
        out (CRTC+1),a
        in a,(CRTC+1)
        inc c
        cp $2A
        jr nz,.known
        inc c
        ld a,$02
        out (CONTROL),a
        ld (hl),$A5
        ld a,$06
        out (CONTROL),a
        ld a,(hl)
        cp $5A
        jr nz,.known
        inc c
.known: ld a,c
        exx
        ld d,a
        ld e,0
        exx
        ld hl,$4000             ; where does the RAM end?
.size:  ld a,(hl)
        cpl
        ld (hl),a
        cp (hl)
        jr nz,.sized
        ld a,h
        add a,$40
        ld h,a
        cp $C0
        jr nz,.size
.sized: ld a,h
        exx
        ld b,a
        exx
        ld c,h
        ld d,0
        ld ix,.first
        jp ram_test
.first: ld a,e
        exx
        or e
        ld e,a
        ld a,d
        exx
        or a
        jr z,.tested
        ld a,$16                ; the RAM above, with the program's characters
        out (CONTROL),a
        ld d,$F0
        ld c,$10
        ld ix,.second
        jp ram_test
.second:
        ld a,e
        exx
        or e
        ld e,a
        ld a,d
        exx
        cp 3
        jr nz,.tested
        ld a,$02
        out (CONTROL),a
        ld d,$F0
        ld c,$10
        ld ix,.third
        jp ram_test
.third: ld a,e
        exx
        or e
        ld e,a
        exx
.tested:
        ld sp,STACK
        exx
        ld a,d
        ld (KIND),a
        push bc                 ; the first page without RAM
        push de                 ; faults
        ld hl,REPORT
        ld (RPTR),hl
        ld a,$06
        out (CONTROL),a
        ld a,SCREEN/256
        out (PAGE),a
        ld hl,crtc
        ld b,16
        ld c,0
.crtc:  ld a,(KIND)
        cp 2
        jr c,.clear
        ld a,c
        out (CRTC),a
        ld a,(hl)
        out (CRTC+1),a
        inc hl
        inc c
        djnz .crtc
.clear: ld hl,SCREEN
        ld bc,PITCH*ROWS
.blank: ld a,' '
        call cell
        inc hl
        dec bc
        ld a,b
        or c
        jr nz,.blank
        ld a,$0F                ; the keyboard: A selects its rows, and B's bits are all inputs
        out (PIO+1),a
        ld a,$CF
        out (PIO+3),a
        ld a,$FF
        out (PIO+3),a

        ld hl,t_title
        call print
        ld a,(KIND)
        add a,a
        ld e,a
        ld d,0
        ld hl,kinds
        add hl,de
        ld a,(hl)
        inc hl
        ld h,(hl)
        ld l,a
        call print
        ld hl,t_ram
        call print
        pop de
        pop bc
        push de
        ld a,b
        call hex
        ld hl,t_pages
        call print
        pop de
        ld a,e
        or a
        call verdict
        ld hl,t_switches
        call print
        in a,(SWITCHES)
        call hex
        ld hl,SCREEN+PITCH*8    ; every character
        xor a
.shown: call cell
        inc hl
        inc a
        jr nz,.shown
        ld a,(KIND)
        cp 1
        call z,colours
        call nc,patterns

        ld hl,t_sound
        call print
        ld c,20
.pitch: ld d,200
.click: ld a,d
        and 1
        rlca
        rlca
        rlca
        or $06
        bit 0,c                 ; every other pitch without the picture, whose memory the processor then has to itself
        jr z,.on
        and $FB
.on:    out (CONTROL),a
        ld b,c
.hold:  djnz .hold
        dec d
        jr nz,.click
        ld a,c
        add a,15
        ld c,a
        cp 140
        jr c,.pitch
        ld a,$06
        out (CONTROL),a
        ld a,(KIND)
        cp 1
        jr c,.done
        ld a,SCREEN/256+1       ; the other set
        out (PAGE),a
        call pause
        ld a,SCREEN/256
        out (PAGE),a
        ld a,$16
        out (CONTROL),a
        call pause
        ld a,1                  ; 80 columns for a moment
        out (CRTC),a
        ld a,80
        out (CRTC+1),a
        call pause
        ld a,PITCH
        out (CRTC+1),a
.done:  ld hl,t_done
        call print
        ld a,(KIND)
        cp 2
        call nc,disk
        jp matrix

; The first sector is read and written to the last, which is read again
disk:   ld hl,t_disk
        call print
        ld a,$04                ; the first drive, double density
        out (DRIVE),a
        ld a,$0B
        call command
        rla
        ld hl,t_none
        jp c,print
        ld hl,reading
        ld de,BUFFER
        ld b,1
        call sector
        ld hl,writing
        ld de,BUFFER
        ld b,10
        call sector
        ld hl,reading
        ld de,BUFFER+512
        ld b,10
        call sector
        ld hl,BUFFER
        ld de,BUFFER+512
        ld a,(hl)               ; "<<< DOS >>>", so not both are empty
        cp '<'
        jr nz,.known
        ld b,0
.same:  ld a,(de)               ; 512 bytes
        cp (hl)
        jr nz,.known
        inc hl
        inc de
        ld a,(de)
        cp (hl)
        jr nz,.known
        inc hl
        inc de
        djnz .same
.known:
        call verdict
        ld hl,t_line
        jp print

; Sector B of the track, to or from DE, by the table at HL: the command and what the DMA is told after the address
sector: ld a,b
        out (FDC+2),a
        ld a,$C3
        out (DMA),a
        ld a,$79
        out (DMA),a
        ld a,e
        out (DMA),a
        ld a,d
        out (DMA),a
        ld a,(hl)
        inc hl
        ld b,(hl)
        inc hl
        ld c,DMA
        otir
; The command A; its status
command:
        out (FDC),a
.wait:  in a,(SIGNALS)
        rra
        jr nc,.wait
        in a,(FDC)
        ret

; the length; port A is memory, upwards, and B a port; a byte at a time, when the chip asks; load and go
reading:
        db $84,10
        dw 511
        db $14,$28,$8D,FDC+3,0,$8A,$CF,$87
; a port that is written to is loaded as if it were the source, and then the way is turned round
writing:
        db $A4,12
        dw 511
        db $14,$28,$8D,FDC+3,0,$8A,$CF,$05,$CF,$87

pause:  push bc
        ld bc,0
.wait:  dec bc
        ld a,b
        or c
        jr nz,.wait
        pop bc
        ret

; The colour board's memory, on its last two pages
colours:
        ld hl,$FE00
.next:  ld a,l
        ld (hl),a
        inc hl
        ld a,h
        or a
        jr nz,.next
        scf
        ret

; A pattern of its own for each of the characters from 80, and the V's colours in the other bank
patterns:
        ld a,$16
        out (CONTROL),a
        ld hl,$F800
.next:  ld a,h
        rlca
        xor l
        ld (hl),a
        inc hl
        ld a,h
        or a
        jr nz,.next
        ld a,(KIND)
        cp 3
        jr nz,.done
        ld a,$02
        out (CONTROL),a
        ld hl,$F000
.colour:
        ld (hl),l
        inc hl
        bit 3,h
        jr z,.colour
.done:  ld a,$06
        out (CONTROL),a
        ret

; The character A at HL, or on the 6845 machines at the same place from F000
cell:   push af
        push hl
        push af
        ld a,(KIND)
        cp 2
        jr c,.plain
        ld a,h
        add a,$F0-SCREEN/256
        ld h,a
.plain: pop af
        ld (hl),a
        pop hl
        pop af
        ret

readline:
        push bc
        ld b,c
        inc b
        ld a,$7F
.bit:   rlca
        djnz .bit
        out (PIO),a
        pop bc
        in a,(PIO+2)
        ret

crtc:   db 109,PITCH,60,10,30,2,ROWS,24,0,9,$20,0,0,0,0,0
kinds:  dw t_plain,t_board,t_r,t_v
t_title: db "VITRINE TESTS THE SUPER-80",13,0
t_plain: db "PLAIN",0
t_board: db "COLOUR BOARD",0
t_r:    db "VDUEB",0
t_v:    db "VDUEB, TWO BANKS",0
t_ram:  db 13,"RAM ",0
t_pages: db "00 BYTES ",0
t_switches: db 13,"SWITCHES ",0
t_sound: db 13,"SOUND",0
t_disk: db "DISK ",0
t_none: db "NONE"
t_line: db 13,0
t_done: db " DONE",13,0
        include "../common/z80_ram_test.asm"
        include "../common/z80_report.asm"
        include "../common/z80_text.asm"
        include "../common/z80_matrix.asm"
read_line equ readline          ; keys_look isn't used
at_line equ readline
key_wanted equ HELD
KEYLINES equ LINES
