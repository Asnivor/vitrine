; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; A test ROM for the Epson PX-4 and PX-4+, at 0000 to 7FFF. It tests the RAM, that under the ROM as well, the places of the
; ROM capsules, the free-running counter and its interrupt, the clock, the serial unit, a disk unit's answer to a call, the
; RAM disk, the printer and the loudspeaker. Then it shows the code of each key. The switch turns it off.
; What it writes on the screen is in RAM too, 32 characters to a line from COPY, of which the display shows 30.
        cpu z80

P_CTL1  equ $00
P_CMD   equ $01
P_CTL2  equ $02
P_MASK  equ $04
P_BANK  equ $05
P_SIO   equ $06
P_VADR  equ $08
P_YOFF  equ $09
P_DATA  equ $14
P_MODE  equ $15                 ; read: status
P_LINES equ $16
P_PRN   equ $17
P_SWR   equ $18
P_IOCTL equ $19
P_RDISK equ $90

VAR     equ $8000
CURSOR  equ VAR                 ; column and line
TICKS   equ VAR+2               ; overflows of the counter
KEYS    equ VAR+4               ; codes that came
LASTKEY equ VAR+5
CLOCK   equ VAR+8               ; eight digits of the time
CODE    equ $8100
VECTORS equ $8700
STACK   equ $8700
COPY    equ $8800
SCREEN  equ $9000
RAM_FIRST equ $80
RAM_END equ 0

        org $0000
        di
        xor a
        out (P_MASK),a
        out (P_BANK),a
        out (P_IOCTL),a
        out (P_CTL2),a
        ld a,SCREEN/256
        out (P_VADR),a
        ld a,$80
        out (P_YOFF),a
        include "../common/ram8080.asm"
        ld sp,STACK
        push bc                 ; C = a fault, B = where the RAM ends
        ld hl,VAR
        ld de,VAR+1
        ld bc,$00FF
        ld (hl),0
        ldir
        ld hl,COPY
        ld de,COPY+1
        ld bc,32*8-1
        ld (hl),' '
        ldir
        ld hl,SCREEN
        ld de,SCREEN+1
        ld bc,32*64-1
        ld (hl),0
        ldir

        ld de,$0000
        ld hl,t_title
        call print_at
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

; the RAM under the ROM and the capsules' places, from a program above them
        ld hl,low
        ld de,CODE
        ld bc,low_end-low
        ldir
        call CODE
        push hl
        ld de,$0200
        ld hl,t_low
        call print_at
        ld a,c
        or a
        call verdict
        ld hl,t_capsules
        call print
        pop hl
        ld a,h
        call hex
        ld a,l
        call hex

; the counter: 100h of its counts are 1536 clocks
        in a,(P_CTL1)
        ld l,a
        in a,(P_CTL1+1)
        ld h,a
        ld b,64                 ; 13 clocks each and 8 at the end
.wait:  djnz .wait
        in a,(P_CTL1)
        ld e,a
        in a,(P_CTL1+1)
        ld d,a
        ex de,hl
        or a
        sbc hl,de
        push hl
        ld de,$0300
        ld hl,t_counter
        call print_at
        pop hl
        ld a,h
        call hex
        ld a,l
        call hex

; the interrupts
        ld hl,VECTORS+$F0
        ld de,on_key
        call vector
        ld hl,VECTORS+$F6
        ld de,on_overflow
        call vector
        ld a,VECTORS/256
        ld i,a
        im 2
        ld a,$04
        out (P_CMD),a
        ld a,$08
        out (P_MASK),a
        ei
.first_one:                     ; count from an overflow on
        ld a,(TICKS)
        or a
        jr z,.first_one
        xor a
        ld (TICKS),a
        ld hl,0                 ; 65536 times 26 clocks: 4.3 overflows
.loop:  dec hl
        ld a,h
        or l
        jr nz,.loop
        ld hl,t_overflow
        call print
        ld a,(TICKS)
        call hex

; the clock
        ld a,$07
        call sub
        ld hl,CLOCK
        ld b,8
        jr .first
.digit: xor a
        call sub
.first: ld (hl),a
        inc hl
        djnz .digit
        ld de,$0400
        ld hl,t_clock
        call print_at
        ld hl,CLOCK
        ld a,(hl)               ; the year's tens and units
        rlca
        rlca
        rlca
        rlca
        inc hl
        or (hl)
        ld b,4
        jr .part0
.part:  inc hl
        ld a,(hl)
.part0: call hex
        djnz .part

; the serial unit: a character at 9600 baud to nowhere, and its transmitter is empty again. Then a disk unit is called at
; 38400 baud, which says 06 if it is there
        ld a,$70
        out (P_CTL1),a
        ld a,$04
        out (P_MODE),a
        ld a,$05
        out (P_LINES),a
        ld a,$08
        out (P_SWR),a
        ld a,$55
        out (P_DATA),a
        in a,(P_MODE)
        and $04
        ld c,a
        ld hl,$0400
.leave: dec hl
        ld a,h
        or l
        jr nz,.leave
        in a,(P_MODE)
        and $04
        xor $04
        or c
        ld de,$0500
        ld hl,t_serial
        push af
        call print_at
        pop af
        call verdict
        ld a,$B0
        out (P_CTL1),a
        ld a,$04
        out (P_SWR),a
        ld hl,call
        ld b,5
.call:  in a,(P_MODE)
        and $01
        jr z,.call
        ld a,(hl)
        out (P_DATA),a
        inc hl
        djnz .call
        ld hl,$1000
.hear:  in a,(P_MODE)
        and $02
        jr nz,.heard
        dec hl
        ld a,h
        or l
        jr nz,.hear
.heard: ld hl,t_disk
        call print
        in a,(P_DATA)
        call hex

; the RAM disk of the PX-4+: a byte in each of its two banks
        ld de,$0600
        ld hl,t_ramdisk
        call print_at
        in a,(P_RDISK+4)
        rlca
        ld hl,t_none
        jr c,.nodisk
        ld a,$A5
        ld c,0
        call disk_at
        out (P_RDISK+3),a
        ld a,$5A
        ld c,1
        call disk_at
        out (P_RDISK+3),a
        ld c,0
        call disk_at
        in a,(P_RDISK+3)
        cp $A5
        ld hl,t_fault
        jr nz,.nodisk
        ld c,1
        call disk_at
        in a,(P_RDISK+3)
        cp $5A
        jr nz,.nodisk
        ld hl,t_good
.nodisk: call print

; the printer
        ld hl,t_title
.paper: ld a,(hl)
        or a
        jr z,.printed
        out (P_PRN),a
        ld a,$01
        out (P_IOCTL),a
        xor a
        out (P_IOCTL),a
        inc hl
        jr .paper
.printed:
; a tone: 180 waves of 440 Hz
        ld b,180
.wave:  ld a,$80
        call .half
        xor a
        call .half
        djnz .wave
        jr .quiet
.half:  out (P_IOCTL),a
        ld de,161
.hold:  dec de                  ; 26 clocks
        ld a,d
        or e
        jr nz,.hold
        ret
.quiet: ld hl,t_tone
        call print

        ld a,$02                ; what waits goes first: the status
        call sub
        ld a,$01
        out (P_MASK),a
        ld hl,t_done
        call print

.idle:  halt
        ld a,(LASTKEY)
        or a
        jr z,.idle
        ld c,a
        xor a
        ld (LASTKEY),a
        ld de,$0700
        ld a,(KEYS)
        dec a
        and $0F
        add a,a
        add a,e
        ld e,a
        ld (CURSOR),de
        ld a,c
        call hex
        jr .idle

; the RAM disk's address: C the bank, the rest 1234
disk_at:
        push af
        ld a,$34
        out (P_RDISK),a
        ld a,$12
        out (P_RDISK+1),a
        ld a,c
        out (P_RDISK+2),a
        pop af
        ret

; ---- the interrupts
on_overflow:
        push af
        push hl
        ld a,$04
        out (P_CMD),a
        ld hl,TICKS
        inc (hl)
        pop hl
        pop af
        ei
        ret

on_key: push af
        push hl
        ld a,$02
        call sub
        cp $C0                  ; a status without the switch: it was moved to off
        jr c,.key
        and $01
        jr nz,.seen
        ld a,$01
        call sub
.off:   jr .off
.key:   ld (LASTKEY),a
        ld hl,KEYS
        inc (hl)
.seen:  pop hl
        pop af
        ei
        ret

vector: ld (hl),e
        inc hl
        ld (hl),d
        ret

; ---- the RAM at 0000 to 7FFF: C = 0 if it holds its own addresses. H and L are what the capsules' windows have at DFFF
low:    ld a,$40
        out (P_BANK),a
        ld hl,0
.fill:  ld a,l
        xor h
        ld (hl),a
        inc hl
        bit 7,h
        jr z,.fill
        ld hl,0
        ld c,0
.check: ld a,l
        xor h
        cp (hl)
        jr z,.same
        ld c,1
.same:  inc hl
        bit 7,h
        jr z,.check
        ld a,$80
        out (P_BANK),a
        ld a,($DFFF)
        ld h,a
        ld a,$C0
        out (P_BANK),a
        ld a,($DFFF)
        ld l,a
        xor a
        out (P_BANK),a
        ret
low_end:

; ---- a byte to the uPD7508 and the one it gives back, in A
sub:    out (P_SIO),a
        ld a,$02
        out (P_CMD),a
.wait:  in a,(P_CTL1+5)
        and $08
        jr z,.wait
        in a,(P_SIO)
        ret

; ---- text
print_at:
        ld (CURSOR),de
print:  ld a,(hl)
        or a
        ret z
        call putc
        inc hl
        jr print

putc:   push hl
        push de
        push bc
        ld c,a
        ld de,(CURSOR)
        ld a,d                  ; 32 characters to a line
        rrca
        rrca
        rrca
        or e
        ld l,a
        ld h,COPY/256
        ld (hl),c
        ld a,d                  ; and 32 bytes to each of its eight rows
        add a,SCREEN/256
        ld h,a
        ld l,e
        push hl
        ld a,c
        sub font_first
        ld l,a
        ld h,0
        add hl,hl
        add hl,hl
        add hl,hl
        ld bc,font
        add hl,bc
        ex de,hl
        pop hl
        ld b,8
.row:   ld a,(de)
        ld (hl),a
        inc de
        ld a,l
        add a,32
        ld l,a
        djnz .row
        ld hl,CURSOR
        inc (hl)
        pop bc
        pop de
        pop hl
        ret

verdict:
        ld hl,t_good
        jr z,.good
        ld hl,t_fault
.good:  jp print

hex:    push af
        rrca
        rrca
        rrca
        rrca
        call .digit
        pop af
        push af
        call .digit
        pop af
        ret
.digit: and $0F
        add a,'0'
        cp '9'+1
        jr c,.put
        add a,7
.put:   jp putc

call:   db $04,$31,$31,$23,$05

t_title: db "VITRINE TEST ROM - EPSON PX-4",0
t_ram:  db "RAM FROM 80 TO ",0
t_low:  db "LOW RAM ",0
t_capsules: db "  CAPSULES ",0
t_counter: db "COUNTER ",0
t_overflow: db "  OVERFLOWS ",0
t_clock: db "CLOCK ",0
t_serial: db "SERIAL ",0
t_disk: db "  DISK ",0
t_ramdisk: db "RAM DISK ",0
t_none: db "NONE",0
t_tone: db "  TONE",0
t_done: db "  DONE",0
t_good: db "GOOD",0
t_fault: db "FAULT",0
        include "../common/font.asm"
