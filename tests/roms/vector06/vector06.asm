; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Vector-06C: 2K at 0 in the place of its loader. What it writes:
;   line 0      the title
;   line 1      where it runs: it leaves itself in the RAM below the ROM, where Lock and Reset start it again
;   line 2      the RAM above it, the picture's too, tested before anything is written
;   lines 3-4   the RAM disks: how many banks of 64K, whether the first of each is good, and the stack's own window
;   line 5      two of the disk controller's registers
;   line 6      the timer's three voices, then the speaker
;   line 7      the AY, if it is fitted
;   line 8      the Covox, which only sounds with the ROM out
;   line 9      a loop between two of the picture's interrupts, whose length the RAM's turns decide
;   lines 12-15 the sixteen colours; the picture scrolls once round, and is 512 dots wide for a moment
;   lines 28-29 the keyboard's eight columns and its three shift keys; then the sticks: S 1 and 2, P 1 and 2, USPID
; Only instructions of the 8080, in the Z80's names.
        cpu z80
RAM_FIRST equ 8
RAM_END equ 0
COPY    equ $7000
CURSOR  equ $7C00
IDLE    equ $7C10
SEEN    equ $7C30
LOOK    equ $7C50
TICKS   equ $7C70
STACK   equ $7F00
ROWS    equ 14
KEYS_AT equ 28*256
TEXT    equ $E0                 ; the plane of colour 1
PPI     equ 0                   ; the ports go backwards: control, C, B (border and width), A (scroll and columns)
PORT_C  equ 1
BORDER  equ 2
SCROLL  equ 3
SOCKET  equ 4                   ; control, C, B, A
TIMER   equ 8                   ; control, 2, 1, 0
PALETTE equ $0C
STICKS  equ $0E
RAM_DISK equ $10
AY      equ $14
DISK    equ $18                 ; data, sector, track, command

        org 0
        jp start
        ds $38-3
        push af                 ; RST 7: a picture begins
        ld a,(TICKS)
        inc a
        ld (TICKS),a
        pop af
        ei
        ret

start:  xor a
        out (RAM_DISK),a
        out (RAM_DISK+1),a
        ld a,$88                ; all out but the upper half of C
        out (PPI),a
        ld a,$FF
        out (SCROLL),a
        include "../common/ram8080.asm"
tests:  ld sp,STACK
        push bc
        ld hl,0                 ; the ROM stays as it is, and the RAM doesn't
        ld a,(hl)
        cpl
        ld (hl),a
        cp (hl)
        cpl
        ld (hl),a
        push af
        ld hl,0
.copy:  ld a,(hl)
        ld (hl),a
        inc hl
        ld a,h
        cp 8
        jp nz,.copy
        ld h,$80
        ld b,0
        call region             ; which leaves the picture empty
        call clear_copy
        xor a
        ld (TICKS),a
        ei
        halt
        ld hl,colours           ; a colour is written to the place of the one that the beam shows: the border's
        ld b,16
.colour: ld a,16
        sub b
        out (BORDER),a
        ld a,(hl)
        inc hl
        out (PALETTE),a
        dec b
        jp nz,.colour
        xor a
        out (BORDER),a

        ld hl,0
        ld (CURSOR),hl
        ld hl,title
        call print
        call say
        db 0,1,"FROM THE ",0
        pop af
        push af
        ld hl,t_ram
        jp z,.place
        ld hl,t_rom
.place: call print
        call say
        db 0,2,"RAM TO ",0
        pop af
        pop bc
        push af
        ld a,b
        call hex
        ld a,' '
        call putc
        ld a,c
        or a
        call verdict

        call say
        db 0,3,"RAM DISKS: ",0
        ld c,0                  ; how many banks there are
        ld d,4                  ; each bank keeps its number if it is there
.mark:  dec d
        ld a,d
        or $E0
        out (RAM_DISK),a
        out (RAM_DISK+1),a      ; the first one's window comes first, so the second is written after it
        ld a,d
        ld ($9000),a
        xor a
        out (RAM_DISK),a
        ld a,d
        or $10
        ld ($9000),a
        xor a
        out (RAM_DISK+1),a
        ld a,d
        or a
        jp nz,.mark
        ld a,$FF
        ld ($9000),a
.first: ld a,d
        or $E0
        out (RAM_DISK),a
        ld a,($9000)
        cp d
        jp nz,.next
        inc c
.next:  xor a
        out (RAM_DISK),a
        ld a,d
        or $E0
        out (RAM_DISK+1),a
        ld a,($9000)
        sub $10
        cp d
        jp nz,.after
        inc c
.after: xor a
        out (RAM_DISK+1),a
        inc d
        ld a,d
        cp 4
        jp nz,.first
        xor a
        ld ($9000),a
        ld a,c
        call hex
        call say
        db 14,3,"BANKS ",0
        ld a,c
        or a
        jp z,.no_disks
        ld a,$E0
        out (RAM_DISK),a
        ld h,$80
        ld b,0
        call region
        ld a,0
        out (RAM_DISK),a
        call verdict
        call say
        db 0,4,"STACK WINDOW ",0
        ld hl,0
        ld ($6FFE),hl
        add hl,sp
        ld bc,$5AA5
        di
        ld a,$14                ; the second bank
        out (RAM_DISK),a
        ld sp,$7000
        push bc
        ld b,a
        pop de
        xor a
        out (RAM_DISK),a
        ld sp,hl
        ei
        ld hl,($6FFE)           ; nothing has come to the RAM
        ld a,h
        or l
        ld b,a
        ld a,d
        xor $5A
        or b
        ld b,a
        ld a,e
        xor $A5
        or b
        call verdict
.no_disks:
        call say
        db 0,5,"DISK CONTROLLER ",0
        ld a,$5A
        out (DISK+2),a
        cpl
        out (DISK+1),a
        in a,(DISK+2)
        ld b,a
        in a,(DISK+1)
        add a,b
        inc a
        call verdict

        call say
        db 0,6,"TIMER AND SPEAKER",0
        ld a,$36
        out (TIMER),a
        ld a,$76
        out (TIMER),a
        ld a,$B6
        out (TIMER),a
        ld a,lo(3409)           ; A, C sharp and E of 1.5 MHz
        out (TIMER+3),a
        ld a,hi(3409)
        out (TIMER+3),a
        ld a,8
        call pause
        ld a,lo(2706)
        out (TIMER+2),a
        ld a,hi(2706)
        out (TIMER+2),a
        ld a,8
        call pause
        ld a,lo(2275)
        out (TIMER+1),a
        ld a,hi(2275)
        out (TIMER+1),a
        ld a,8
        call pause
        ld a,$30                ; mode 0 without a count: silence
        out (TIMER),a
        ld a,$70
        out (TIMER),a
        ld a,$B0
        out (TIMER),a
        ld bc,200
.speaker: ld a,1
        out (PORT_C),a
        call half
        xor a
        out (PORT_C),a
        call half
        dec bc
        ld a,b
        or c
        jp nz,.speaker

        call say
        db 0,7,"AY: ",0
        ld hl,tones
.ay:    ld a,(hl)               ; pairs of a register and its value, up to a number that isn't one
        inc hl
        cp 16
        jp nc,.set
        out (AY+1),a
        ld a,(hl)
        inc hl
        out (AY),a
        jp .ay
.set:   xor a
        out (AY+1),a
        in a,(AY)
        ld hl,t_fitted
        cp $5A
        jp z,.fitted
        ld hl,t_none
.fitted: call print
        ld a,12
        call pause
        ld a,7
        out (AY+1),a
        ld a,$3F
        out (AY),a

        call say
        db 0,8,"COVOX: A SAWTOOTH",0
        ld a,$82                ; port A out
        out (SOCKET),a
        ld b,200
        xor a
.saw:   out (SOCKET+3),a
        add a,8
        jp nz,.saw
        dec b
        jp nz,.saw
        ld a,$92                ; and in, with B: the sticks
        out (SOCKET),a

        call say
        db 0,9,"PICTURE ",0
        ld a,1
        call pause
        ld hl,TICKS
        ld a,(hl)
        ld de,0
.wait:  inc de
        cp (hl)
        jp z,.wait
        ex de,hl
        call hex4

        ld d,0                  ; the colours, two columns of each: a plane has one of the number's bits
.stripe: ld e,3
.plane: ld a,e
        rrca
        rrca
        rrca
        add a,$80
        add a,d
        ld h,a                  ; the column in this plane
        ld l,255-15*8-7
        ld a,d
        rrca
        ld b,e                  ; the last plane has bit 0
.bit:   inc b
        ld c,a
        ld a,b
        cp 4
        ld a,c
        jp z,.found
        rrca
        jp .bit
.found: and 1
        jp z,.empty
        ld b,32
.fill:  ld (hl),$FE
        inc l
        dec b
        jp nz,.fill
.empty: dec e
        jp p,.plane
        inc d
        ld a,d
        cp 32
        jp nz,.stripe
        ld a,$11                ; 512 dots, and a border of two colours
        out (BORDER),a
        ld a,10
        call pause
        xor a
        out (BORDER),a
        ld b,32
        ld c,$FF
.scroll: ld a,c
        sub 8
        ld c,a
        out (SCROLL),a
        halt
        dec b
        jp nz,.scroll

        call say
        db 0,26,"DONE",0
        jp keys

; A pictures; A is 0 after it
pause:  halt
        dec a
        jp nz,pause
        ret

half:   ld d,40
.wait:  dec d
        jp nz,.wait
        ret

; the columns share a port with the scroll, so that this is done in the first lines of a picture
look:   halt
        ld a,$8A
        out (PPI),a
        ld c,$FE
        ld b,8
.column: ld a,c
        out (SCROLL),a
        in a,(BORDER)
        ld (hl),a
        inc hl
        ld a,c
        rlca
        ld c,a
        dec b
        jp nz,.column
        in a,(PORT_C)
        and $E0
        ld (hl),a
        inc hl
        ld a,$88
        out (PPI),a
        xor a
        out (BORDER),a
        cpl
        out (SCROLL),a
        in a,(STICKS)
        ld (hl),a
        inc hl
        in a,(STICKS+1)
        ld (hl),a
        inc hl
        ld a,$20                ; one P stick, then the other
        out (SOCKET+1),a
        in a,(SOCKET+2)
        ld (hl),a
        inc hl
        ld a,$40
        out (SOCKET+1),a
        in a,(SOCKET+2)
        ld (hl),a
        inc hl
        in a,(SOCKET+3)
        ld (hl),a
        ret

; the character with the pattern at HL, at line D and column E: a column is 256 bytes from the bottom up
glyph:  ld a,e
        add a,TEXT
        ld b,a
        ld a,d
        add a,a
        add a,a
        add a,a
        cpl
        ld c,a
        ld d,8
.row:   ld a,(hl)
        ld (bc),a
        inc hl
        dec c
        dec d
        jp nz,.row
        ret

title:  db "VITRINE TEST ROM - VECTOR-06C",0
t_rom:  db "ROM",0
t_ram:  db "RAM",0
t_fitted: db "FITTED",0
t_none: db "NONE",0
tones:  db 7,$38,8,15,9,12,10,12,1,1,2,$20,3,1,4,$E0,5,0,0,$5A,16
colours: db $00,$FF,$07,$38,$C0,$3F,$C7,$F8,$52,$04,$20,$80,$24,$84,$A0,$27
        include "../common/keys8080.asm"
        include "../common/region8080.asm"
        include "../common/say8080.asm"
        include "../common/screen8080.asm"
        include "../common/text8080.asm"
        include "../common/font.asm"
