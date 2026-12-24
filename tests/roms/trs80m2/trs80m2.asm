; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the TRS-80 Model II and Model 12: 2K in the place of the boot ROM, and after it in the file
; the 2K of characters. It tests the video RAM and the RAM, first from the ROM and then from a copy that it runs in the
; RAM under the ROM; finds which of the fifteen pages are there and tests them; swaps the halves on a Model 12; counts
; loops, timer and counter interrupts between two of the clock's NMIs; copies a block by DMA, whose interrupt says in
; its vector why it came; reads the PIO, the serial chip and the disk controller; shows every character both ways;
; beeps (a Model 12); and shows what the keyboard sends, which arrives by interrupt.
; A key held at the start asks for another picture: 4 for 40 wide columns, 5 for a blank one.
        cpu z80
PIOA    equ $E0                 ; its data; its control is two further on
TRACK   equ $E5
SECTOR  equ $E6
DRIVE   equ $EF
CTC     equ $F0
SIO     equ $F6                 ; port A's control, then B's
DMA     equ $F8
ROMON   equ $F9
CRTC    equ $FC                 ; written: the register, and the next port its value
KEYBOARD equ $FC                ; read
CLOCK   equ $FE                 ; read: takes the NMI away
LATCH   equ $FF                 ; bits 0 to 3 the page, 4 wide, 5 the NMI, 6 blank, 7 the video RAM. Read: 7 a key
BEEP    equ $A0
SWAP    equ $A8

VIDEO   equ $F800
STACK   equ $7E00
VECTORS equ $7E00               ; sixteen, for I and an interrupt's vector
VARS    equ $7E40
CURSOR  equ VARS
LINE    equ VARS+2
COLUMNS equ VARS+4
TICKS   equ VARS+6
COUNT   equ VARS+7
CAUSE   equ VARS+9              ; the DMA's handler was here
SHOWN   equ VARS+10             ; the latch as it is
F_VIDEO equ VARS+11
F_RAM   equ VARS+12
F_UNDER equ VARS+13
F_PAGES equ VARS+14
SWAPPED equ VARS+36
NEXT    equ VARS+16             ; keys: where the next goes, and the next to show
OLDEST  equ VARS+18
FOUND   equ VARS+20             ; what each of the fifteen pages answered
KEYS    equ $7F00               ; 256 of them, round and round
COPIED  equ $6000

        org 0
        di
        jp begin

        org $66                 ; thirty times a second
        push af
        in a,(CLOCK)
        ld a,(TICKS)
        inc a
        ld (TICKS),a
        pop af
        retn

begin:  ld a,$80
        out (LATCH),a
        ld a,$FF
        out (DRIVE),a
        ld hl,registers
        ld b,0
crtc:   ld a,b
        out (CRTC),a
        ld a,(hl)
        out (CRTC+1),a
        inc hl
        inc b
        ld a,b
        cp 16
        jr nz,crtc
; no stack yet
        ld hl,VIDEO
        ld de,$800
        exx
        ld hl,VIDEO
        ld de,$800
        exx
        ld ix,video_done
        jp ramtest
video_done:
        ld i,a                  ; the one place left to keep it
        ld hl,$1000
        ld de,$7000
        exx
        ld hl,$1000
        ld de,$7000
        exx
        ld ix,ram_done
        jp ramtest
ram_done:
        exx
        ld sp,STACK
        ld (F_RAM),a
        ld a,i
        ld (F_VIDEO),a

; ---- the RAM under the ROM: from here on this runs there ----
        ld hl,0
        ld de,0
        ld bc,$800
        ldir
        xor a
        out (ROMON),a
        ld hl,$800
        ld de,$800
        call testmem
        ld b,a
        ld hl,last              ; a byte that the ROM and the RAM have each their own of
        ld (hl),$5A
        ld a,1
        out (ROMON),a
        ld a,(hl)
        ld c,a
        xor a
        out (ROMON),a
        ld a,c
        cp $A5
        jr nz,.fault
        ld a,(hl)
        cp $5A
        jr z,.kept
.fault: ld b,1
.kept:  ld a,b
        ld (F_UNDER),a

; ---- the pages: each gets its number, the last first ----
        ld b,15
.mark:  ld a,b
        out (LATCH),a
        ld ($8000),a
        djnz .mark
        ld hl,FOUND
        ld b,1
.look:  ld a,b
        out (LATCH),a
        ld a,($8000)
        ld (hl),a
        inc hl
        inc b
        ld a,b
        cp 16
        jr nz,.look
        xor a
        ld (F_PAGES),a
        ld hl,FOUND
        ld b,1
.test:  ld a,(hl)
        cp b
        jr nz,.next
        out (LATCH),a
        push hl
        push bc
        ld de,$8000
        cp 14
        jr c,.whole
        ld de,$4000             ; the Model 12's odd 16K
.whole: ld hl,$8000
        call testmem
        ld hl,F_PAGES
        or (hl)
        ld (hl),a
        pop bc
        pop hl
.next:  inc hl
        inc b
        ld a,b
        cp 16
        jr nz,.test

; ---- the Model 12's swap: page 1 below, and the lower half above. No stack or variable meanwhile ----
        ld a,$C3
        ld ($1000),a
        ld a,1
        out (LATCH),a
        out (ROMON),a
        ld a,$3C
        ld ($9000),a
        ld a,1
        out (SWAP),a
        ld a,($9000)
        ld b,a
        ld a,($1000)
        ld c,a
        xor a
        out (SWAP),a
        out (ROMON),a
        ld h,b
        ld l,c
        ld (SWAPPED),hl

; ---- the picture ----
        ld hl,80
        ld a,$80
        ld (SHOWN),a
        out (LATCH),a
        ld (COLUMNS),hl
        in a,(LATCH)
        rla
        jr nc,.plain
        in a,(KEYBOARD)
        cp '5'
        jr nz,.wide
        ld a,$C0
        ld (SHOWN),a
        jr .plain
.wide:  cp '4'
        jr nz,.plain
        ld a,$90
        ld (SHOWN),a
        ld hl,40
        ld (COLUMNS),hl
        ld a,1
        out (CRTC),a
        ld a,40
        out (CRTC+1),a
.plain: ld hl,VIDEO
        ld (CURSOR),hl
        ld (LINE),hl
        ld de,VIDEO+1
        ld bc,$7FF
        ld (hl),' '
        ldir
        ld hl,t_title
        call print
        ld a,(F_VIDEO)
        call verdict
        ld hl,t_ram
        call print
        ld a,(F_RAM)
        call verdict
        ld hl,t_under
        call print
        ld a,(F_UNDER)
        call verdict
        ld hl,t_pages
        call print
        ld hl,FOUND
        ld b,15
.page:  ld a,(hl)
        inc hl
        call digit
        djnz .page
        ld a,' '
        call putc
        ld a,(F_PAGES)
        call verdict
        ld hl,t_swap
        call print
        ld hl,(SWAPPED)
        call hexword

; ---- interrupts: the table, then the clock's NMI against loops ----
        ld hl,VECTORS
        ld b,16
.fill:  ld (hl),lo(stray)
        inc hl
        ld (hl),hi(stray)
        inc hl
        djnz .fill
        ld hl,counted
        ld (VECTORS),hl
        ld (VECTORS+2),hl
        ld (VECTORS+4),hl
        ld hl,typed
        ld (VECTORS+6),hl
        ld hl,moved
        ld (VECTORS+$14),hl
        ld hl,KEYS
        ld (NEXT),hl
        ld (OLDEST),hl
        ld a,hi(VECTORS)
        ld i,a
        im 2
        ld a,(SHOWN)
        or $20
        ld (SHOWN),a
        out (LATCH),a
        call tick
        ld bc,0
        ld hl,TICKS
        ld a,(hl)
.loop:  inc bc
        cp (hl)
        jr z,.loop
        push bc
        ld hl,t_loops
        call print
        pop hl
        call hexword

; ---- the CTC: channel 0 by its prescaler, channel 2 by its 2 MHz, channel 1's clock ----
        xor a
        out (CTC),a             ; the vectors
        ld a,$A7
        out (CTC),a
        ld a,125
        out (CTC),a
        ld b,6
        call count_ticks
        ld a,$03
        out (CTC),a
        ld hl,t_timer
        call show_count
        ld a,$C7
        out (CTC+2),a
        xor a
        out (CTC+2),a
        ld b,1
        call count_ticks
        ld a,$03
        out (CTC+2),a
        ld hl,t_counter
        call show_count
        ld a,$47
        out (CTC+1),a
        xor a
        out (CTC+1),a
        ld b,40
.wait:  djnz .wait
        in a,(CTC+1)
        neg
        jr z,.still             ; a Model 12's isn't clocked
        ld a,1
.still: push af
        ld a,$03
        out (CTC+1),a
        ld hl,t_clocked
        call print
        pop af
        call digit

; ---- the DMA: 256 bytes, then its interrupt with the cause in the vector ----
        xor a
        ld (CAUSE),a
        ld hl,COPIED
        ld b,a
.clear: ld (hl),a
        inc hl
        djnz .clear
        ld hl,program
        ld b,program_end-program
        ld c,DMA
        otir
        ei
        call tick
        di
        ld hl,0
        ld de,COPIED
        ld bc,0
.same:  ld a,(de)
        cp (hl)
        jr z,.right
        ld c,1
.right: inc hl
        inc de
        djnz .same
        ld a,(CAUSE)
        cp 1
        jr z,.told
        ld c,1
.told:  push bc
        ld hl,t_dma
        call print
        pop bc
        ld a,c
        call verdict

; ---- the disk controller's registers, the PIO's pins and the serial chip ----
        ld b,0
        ld a,$2D
        out (TRACK),a
        cpl
        out (SECTOR),a
        in a,(TRACK)
        cp $2D
        jr nz,.wrong
        in a,(SECTOR)
        cp $D2
        jr z,.disk
.wrong: ld b,1
.disk:  ld hl,t_disk
        call print
        ld a,b
        call verdict
        ld hl,t_pins
        call print
        ld a,$CF
        out (PIOA+2),a
        ld a,$FF
        out (PIOA+2),a
        in a,(PIOA)
        call hex
        ld hl,t_serial
        call print
        in a,(SIO)
        call hex
        in a,(SIO+1)
        call hex
        ld a,10
        call putc

; ---- every character, both ways ----
        ld hl,(CURSOR)
        xor a
.all:   ld (hl),a
        inc hl
        inc a
        jr nz,.all
        ld (CURSOR),hl
        ld hl,(LINE)            ; 256 characters are four lines of 80, or seven of 40
        ld de,320
        ld a,(COLUMNS)
        cp 80
        jr z,.below
        ld de,280
.below: add hl,de
        ld (LINE),hl
        ld (CURSOR),hl
        ld a,1
        out (BEEP),a
        ld b,8
.beep:  call tick
        djnz .beep
        xor a
        out (BEEP),a
        ld hl,t_done
        call print

; ---- the keyboard, by channel 3's interrupt; the cursor blinks where the next will stand ----
        in a,(KEYBOARD)         ; one still waiting would hold the line
        ld a,$C7
        out (CTC+3),a
        ld a,1
        out (CTC+3),a
        ld a,10
        out (CRTC),a
        ld a,$40
        out (CRTC+1),a
        ei
.next_key:
        ld hl,(CURSOR)
        ld a,14
        out (CRTC),a
        ld a,h
        sub hi(VIDEO)
        out (CRTC+1),a
        ld a,15
        out (CRTC),a
        ld a,l
        out (CRTC+1),a
.idle:  ld hl,(OLDEST)
        ld a,(NEXT)
        cp l
        jr z,.idle
        ld a,(hl)
        inc l
        ld (OLDEST),hl
        call hex
        jr .next_key

; ---- interrupts' handlers ----
counted:
        push hl
        ld hl,(COUNT)
        inc hl
        ld (COUNT),hl
        pop hl
        ei
        reti
typed:  push af
        push hl
        in a,(KEYBOARD)
        ld hl,(NEXT)
        ld (hl),a
        inc l
        ld (NEXT),hl
        pop hl
        pop af
        ei
        reti
moved:  push af
        ld a,(CAUSE)
        inc a
        ld (CAUSE),a
        pop af
        reti
stray:  push af
        ld a,$80
        ld (CAUSE),a
        pop af
        reti

; ---- helpers ----
; HL the first byte, DE how many. A: 0 is good
testmem:
        push hl
        push de
        exx
        pop de
        pop hl
        exx
        ld ix,.done
        jp ramtest
.done:  exx
        ret
; waits for the next NMI
tick:   push hl
        ld hl,TICKS
        ld a,(hl)
.wait:  cp (hl)
        jr z,.wait
        pop hl
        ret
; counts interrupts over B of the clock's
count_ticks:
        call tick
        ld hl,0
        ld (COUNT),hl
        ei
.more:  call tick
        djnz .more
        di
        ret
show_count:
        call print
        ld hl,(COUNT)
        jp hexword
digit:  and 15
        add a,'0'
        cp '9'+1
        jr c,putc
        add a,'A'-'9'-1
putc:   push hl
        push de
        cp 10
        jr z,.line
        ld hl,(CURSOR)
        ld (hl),a
        inc hl
        jr .there
.line:  ld hl,(LINE)
        ld de,(COLUMNS)
        add hl,de
        ld (LINE),hl
.there: ld (CURSOR),hl
        pop de
        pop hl
        ret

        include "../common/z80_print.asm"
        include "../common/z80_ram.asm"

t_title: db "VITRINE TEST ROM - TRS-80 MODEL II",10,"VIDEO RAM ",0
t_ram:  db 10,"RAM BELOW 32K ",0
t_under: db 10,"RAM UNDER THE ROM ",0
t_pages: db 10,"PAGES ",0
t_swap: db 10,"HALVES SWAPPED ",0
t_loops: db 10,"LOOPS A TICK ",0
t_timer: db 10,"TIMER ",0
t_counter: db "  COUNTER ",0
t_clocked: db "  CLOCK 1 ",0
t_dma:  db 10,"DMA ",0
t_disk: db 10,"DISK REGISTERS ",0
t_pins: db 10,"PINS ",0
t_serial: db "  SERIAL ",0
t_done: db "DONE",10,"KEYS ",0

; 80 columns by 24 lines of 10, of 100 by 260; no cursor yet
registers:
        db 99,80,85,8,25,0,24,24,0,9,$20,9,0,0,0,0
; memory to memory, both upwards; at the end an interrupt with vector $10, to which the cause is added
program: db $C3,$7D,0,0,$FF,0,$14,$10,$BD,lo(COPIED),hi(COPIED),$32,$10,$82,$CF,$AB,$B3,$87
program_end:
last:   db $A5

        org $800
        include "../common/font16.asm"
