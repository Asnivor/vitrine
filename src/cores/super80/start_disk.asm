; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; What the "Start Disk" button puts at 0000 and starts. The Super-80's monitor ROM knows nothing of disks: their users loaded a
; starter from tape. This is one of our own. The first sector says which system it is:
; - Super-80 DOS begins with "<<< DOS >>> ", where the rest goes and where it ends; it starts at its first byte.
; - CP/M's own first sector is its command processor's, which jumps into itself: that tells where it goes. The BIOS is 1600h
;   further on.
; python tools/testrom/asm.py src/cores/super80/start_disk.asm start_disk.bin, and into start_disk.h.
        cpu z80
FDC     equ $38                 ; the WD2793: command and status, track, sector, data
SECTOR  equ $3A
DATA    equ $3B
DMA     equ $30                 ; the Z80 DMA
SIGNALS equ $3E                 ; 0 its interrupt, 1 a byte is due
CONTROL equ $3F
DRIVE_A equ $04                 ; double density
SIDE_1  equ $40
FIRST   equ $0400               ; where the first sector is looked at
PRINT   equ $C019               ; the monitor's: the character in B
SECTORS equ 10                  ; to a side

        org 0
        di
        ld a,DRIVE_A
        out (CONTROL),a
.again: ld a,$D0                ; stop whatever it does
        out (FDC),a
        ex (sp),hl
        ex (sp),hl
        in a,(FDC)
        ld a,$0B                ; to track 0
        out (FDC),a
.wait:  in a,(SIGNALS)
        rra
        jr nc,.wait
        in a,(FDC)
        ld hl,FIRST
        ld d,1
        call read
        jr nz,.again            ; no disk yet, perhaps

        ld a,(FIRST)
        ld hl,(FIRST+1)
        cp $C3
        jr z,cpm
        cp '<'
        jr z,dos
        ld hl,none
.print: ld a,(hl)
        or a
        jr z,$
        ld b,a
        push hl
        call PRINT
        pop hl
        inc hl
        jr .print

dos:    ld hl,(FIRST+14)        ; its end
        ld bc,(FIRST+12)        ; and where it goes
        push bc                 ; which is where it starts
        or a
        sbc hl,bc
        ld de,511+20
        add hl,de
        ld a,h                  ; the sectors
        srl a
        ld e,a
        ld hl,-20               ; the first twenty bytes say this and come before
        add hl,bc
        jr load

cpm:    ld a,h
        and $FC
        ld h,a
        ld l,0
        ld bc,$1600
        push hl
        add hl,bc
        ex (sp),hl
        ld e,2*SECTORS

load:   ld d,1
.next:  push hl
        call read
        pop bc
        jr z,.good
        ld h,b
        ld l,c
        jr .next
.good:  inc d
        ld a,d
        cp SECTORS+1
        jr nz,.side
        ld a,DRIVE_A+SIDE_1     ; its sectors are 11 to 20
        out (CONTROL),a
.side:  dec e
        jr nz,.next
        ret                     ; to the start of it

; Sector D of the track to HL, which moves on; NZ after an error. A loop is too slow for a byte each 32 us.
read:   ld (where),hl
        ld a,d
        out (SECTOR),a
        push hl
        ld hl,moves
        ld bc,$100*(started-moves)+DMA
        ld a,$84
        out (FDC),a
        otir
.wait:  in a,(SIGNALS)
        rra
        jr nc,.wait
        pop hl
        ld bc,512
        add hl,bc
        in a,(FDC)
        and $9C
        ret

moves:  db $C3                  ; reset
        db $79                  ; from port B to port A, whose address and the length follow
where:  dw 0
        dw 511
        db $14                  ; port A: memory, upwards
        db $28                  ; port B: a port that stays
        db $8D,DATA,0           ; a byte at a time
        db $8A                  ; when the chip asks, high
        db $CF                  ; load them
        db $87                  ; go
started:
none:   db 13,10,"No system on this disk",0
