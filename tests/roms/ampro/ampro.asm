; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Ampro Little Boards: 4K in the place of the start-up ROM. It tests all 64K of the RAM,
; writes to the terminal on the first serial port, measures the timers and their interrupts, tries the disk controller with
; an empty drive and the SCSI chip with nothing on its bus, prints a line, shows the terminal's looks, rings its bell,
; and then writes each character that comes from the keyboard. TEXT in the RAM has the same, for test.json.
        cpu z80
BOARD   equ $00                 ; drives, side, density, and bit 6: the RAM in the ROM's place
PRINT   equ $01
STROBE  equ $02                 ; and the next one ends it
SCSI    equ $20
IDPORT  equ $29
CTC     equ $40                 ; a channel every 16
SIOA    equ $80
SIOAC   equ $84
SIOB    equ $88
SIOBC   equ $8C
FDCW    equ $C0
FDCR    equ $C4
ROM_OUT equ $40
HIGH    equ $C000               ; what runs with the ROM off
TEXT    equ $F000
VARS    equ $FE00
CURSOR  equ VARS
FAULT   equ VARS+2
TICKS   equ VARS+3
VECTORS equ $FD00
STACK   equ $FF00

        org $0000
        di
        xor a
        out (BOARD),a
        ld hl,$C000
        ld de,$4000
        exx
        ld hl,$C000
        ld de,$4000
        ld ix,.high
        jp ramtest
.high:  ld sp,STACK
        ld (FAULT),a
        ld hl,lowcode           ; the rest, with the RAM behind the ROM
        ld de,HIGH
        ld bc,lowend-lowcode
        ldir
        call HIGH
        ld hl,FAULT
        or (hl)
        ld (hl),a
        ld hl,TEXT
        ld (CURSOR),hl
        ld de,TEXT+1
        ld bc,$7FF
        ld (hl),' '
        ldir

; ---- the serial ports: 2 MHz by 13, and 16 clocks a bit ----
        ld a,$47
        out (CTC),a
        ld a,13
        out (CTC),a
        ld a,$47
        out (CTC+$10),a
        ld a,13
        out (CTC+$10),a
        ld hl,siosetup
        ld bc,(sioend-siosetup)*256+SIOAC
        otir
        ld hl,siosetup
        ld bc,(sioend-siosetup)*256+SIOBC
        otir
        ld a,26                 ; the TeleVideo's and the ADM-3A's: clear the screen
        call send
        ld hl,t_title
        call print
        ld a,(FAULT)
        call verdict

; ---- a timer by 256, and by its interrupt ----
        ld hl,t_loops
        call print
        ld a,$27                ; 256 by 256 cycles
        out (CTC+$20),a
        xor a
        out (CTC+$20),a
        call .turn
        ld hl,0
.count: inc hl
        in a,(CTC+$20)
        cp 128
        jr nz,.count
.past:  inc hl
        in a,(CTC+$20)
        cp 128
        jr z,.past
.again: inc hl
        in a,(CTC+$20)
        cp 128
        jr nz,.again
        call hexword
        jr .ticks
.turn:  in a,(CTC+$20)
        cp 128
        jr nz,.turn
        ret
.ticks: ld hl,t_ticks
        call print
        ld hl,tick
        ld (VECTORS+4),hl
        ld a,VECTORS/256
        ld i,a
        im 2
        xor a
        ld (TICKS),a
        out (CTC),a             ; the vectors' low half
        ld a,$A7
        out (CTC+$20),a
        xor a
        out (CTC+$20),a
        ei
        ld b,10
.wait:  halt
        djnz .wait
        di
        ld a,$03
        out (CTC+$20),a
        ld a,(TICKS)
        call hex

; ---- the disk controller ----
        ld hl,t_disk
        call print
        ld a,$A5
        out (FDCW+1),a
        ld a,$3C
        out (FDCW+2),a
        in a,(FDCR+1)
        call hex
        in a,(FDCR+2)
        call hex
        ld a,' '
        call putc
        ld a,$01                ; the first drive, with nothing in it
        out (BOARD),a
        ld a,$0B                ; restore
        out (FDCW),a
        ld b,20
.start: djnz .start
        ld hl,0
.busy:  inc hl
        in a,(FDCR)
        rra
        jr c,.busy
        call hexword
        ld a,' '
        call putc
        in a,(FDCR)
        and $04                 ; at track 0
        call hex
        xor a
        out (BOARD),a

; ---- the SCSI chip: what it is told it says, and nobody answers ----
        ld hl,t_scsi
        call print
        in a,(IDPORT)
        call hex
        ld a,' '
        call putc
        xor a
        out (SCSI+1),a
        out (SCSI+2),a
        out (SCSI+3),a
        ld a,$81
        out (SCSI),a
        ld a,$05                ; the data and the select line
        out (SCSI+1),a
        in a,(SCSI)
        call hex
        in a,(SCSI+1)
        call hex
        ld b,0
.select:
        djnz .select
        in a,(SCSI+4)
        call hex
        xor a
        out (SCSI+1),a
        in a,(SCSI+4)
        call hex

; ---- the printer, and the second serial port ----
        ld hl,t_line
.print: ld a,(hl)
        or a
        jr z,.printed
        out (PRINT),a
        out (STROBE),a
        out (STROBE+1),a
        push af
.free:  in a,(SIOBC)
        and 4
        jr z,.free
        pop af
        out (SIOB),a
        inc hl
        jr .print
.printed:

; ---- the terminal: a dim text, one that is put in its place, and the bell ----
        ld hl,t_dim
        call sendtext
        ld hl,t_place
        call sendtext
        ld hl,t_keys
        call print

; ---- the keyboard ----
key:    in a,(SIOAC)
        rra
        jr nc,key
        in a,(SIOA)
        call hex
        jr key

tick:   push af
        ld a,(TICKS)
        inc a
        ld (TICKS),a
        pop af
        ei
        reti

; To the terminal alone
sendtext:
        ld a,(hl)
        inc hl
        or a
        ret z
        call send
        jr sendtext
send:   push af
.wait:  in a,(SIOAC)
        and 4
        jr z,.wait
        pop af
        out (SIOA),a
        ret

putc:   push hl
        ld hl,(CURSOR)
        cp 10
        jr z,.line
        ld (hl),a
        inc hl
        ld (CURSOR),hl
        pop hl
        jr send
.line:  ld (hl),' '
        inc hl
        ld (CURSOR),hl
        pop hl
        ld a,13
        call send
        ld a,10
        jr send

siosetup:
        db $18, 4,$44, 3,$C1, 5,$EA, 1,$00 ; reset; 16 clocks, a stop bit; eight bits both ways
sioend:

; Copied to HIGH: the 48K below it with the ROM away. A: the verdict.
lowcode:
        ld a,ROM_OUT
        out (BOARD),a
        ld hl,0
        ld de,$C000
        exx
        ld hl,0
        ld de,$C000
        ld ix,HIGH+lowback-lowcode
        jr ramtest
lowback:
        ld b,a
        xor a
        out (BOARD),a
        ld a,b
        ret
        include "../common/z80_ram.asm"
lowend:
        include "../common/z80_print.asm"

t_title: db "TEST ROM - AMPRO LITTLE BOARD",10,"RAM ",0
t_loops: db 10,"LOOPS ",0
t_ticks: db 10,"TICKS ",0
t_disk: db 10,"DISK ",0
t_scsi: db 10,"SCSI ",0
t_line: db "A LINE FOR THE PRINTER",13,10,0
t_dim:  db 13,10,27,")DIM",27,"( AND BRIGHT",7,0
t_place: db 27,"=",32+23,32+60,"IN ITS PLACE",27,"=",32+9,32,0
t_keys: db "KEYS ",0
        ds $1000-$,$FF
