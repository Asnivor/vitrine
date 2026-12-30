; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for EACA's Genie III, in its 2K. It tests all of the 64K, goes on from a copy of itself in RAM, and
; shows the characters: the ROM's, the blocks and sixteen that it draws. It counts loops between the heartbeat's interrupts;
; tries the disk controller, the serial chip and the clock; beeps, and shows the keyboard. F1 turns the picture to the
; inverse mode while it is held. Its text goes to the printer too.
        cpu z80
DISK    equ $37EC
EVENTS  equ $37E0               ; read: bit 7, the heartbeat, which this answers
KEYS    equ $3800
BEEP    equ $3860
SCREEN  equ $3C00
DRAWN   equ $4400
CLOCK   equ $E0
CLOCKC  equ $E1
SERIAL  equ $E8
MODE    equ $F5
CRTC    equ $F6
BANKS   equ $FA                 ; a bit takes away: 0 the ROM, 1 the screen, 2 its second half, 3 the devices
PRINTER equ $FD
VARS    equ $2000
TICKS   equ VARS
PLACE   equ VARS+2
HELD    equ VARS+32
STACK   equ $3000
LINES   equ 11

        org $1000               ; where the copy runs; the first part runs at 0
        di
        ld a,$0E
        out (BANKS),a
        ld de,$0800
        ld c,$F8
        ld ix,.first-$1000
        jp ram_test-$1000
.first: ld a,e
        ld hl,0
        ld de,$1000
        ld bc,$0800
        ldir
        jp .copy
.copy:  ex af,af'
        ld a,$0F
        out (BANKS),a
        ld de,0
        ld c,8
        ld ix,.second
        jp ram_test
.second: xor a
        out (BANKS),a
        ex af,af'
        or e
        ld sp,STACK
        push af

        ld hl,modes
        ld bc,$1000
.mode:  ld a,c
        out (CRTC),a
        ld a,(hl)
        out (CRTC+1),a
        inc hl
        inc c
        djnz .mode
        ld hl,SCREEN
        ld de,SCREEN+1
        ld bc,$07FF
        ld (hl),' '
        ldir
        ld hl,DRAWN             ; what it draws: each byte its address, turned
        ld bc,$0400
.draw:  ld a,l
        rrca
        rrca
        xor l
        ld (hl),a
        inc hl
        dec bc
        ld a,b
        or c
        jr nz,.draw
        ld hl,SCREEN+5*80       ; all 256 codes
        xor a
.code:  ld (hl),a
        inc hl
        inc a
        jr nz,.code
        ld hl,SCREEN
        ld (PLACE),hl
        ld hl,isr
        ld ($20FF),hl
        ld a,$20
        ld i,a
        im 2
        ei

        ld hl,t_title
        call print
        pop af
        call verdict
        ld hl,t_loops
        call print
        call count_loops

        ld hl,t_disk
        call print
        ld hl,DISK+1
        ld (hl),$55
        inc hl
        ld (hl),$2A
        ld b,0
.wait:  djnz .wait
        ld a,(hl)
        dec hl
        add a,(hl)
        cp $7F
        call verdict

        ld hl,t_serial
        call print
        ld a,$83                ; the divisor
        out (SERIAL+3),a
        ld a,$0C
        out (SERIAL),a
        ld a,$A5
        out (SERIAL+1),a
        in a,(SERIAL)
        ld b,a
        in a,(SERIAL+1)
        add a,b
        cp $B1
        ld a,$03
        out (SERIAL+3),a
        call verdict

        ld hl,t_clock
        call print
        ld a,$40                ; its hold comes with the heartbeat
        out (CLOCKC),a
        ld c,12
.digit: ld a,c
        rlca
        rlca
        rlca
        rlca
        out (CLOCK),a
        ld b,40                 ; the chip takes its time
.settle: djnz .settle
        in a,(CLOCK)
        and 15
        add a,'0'
        call putc
        dec c
        jp p,.digit

        ld hl,t_keys
        call print
        ld de,$0060             ; eight pulls at a time, and as long a rest
.beep:  ld b,8
.pull:  ld (BEEP),a
        ex (sp),hl
        ex (sp),hl
        djnz .pull
        ld b,36
.rest:  djnz .rest
        dec e
        jr nz,.beep
        jp matrix

isr:    push af
        ld a,(EVENTS)
        rlca
        jr nc,.not
        ld a,(TICKS)
        inc a
        ld (TICKS),a
.not:   pop af
        ei
        ret

verdict: ld hl,t_good
        jr z,print
        ld hl,t_fault
print:  ld a,(hl)
        inc hl
        or a
        ret z
        call putc
        jr print
hex16:  ld a,h
        call hex
        ld a,l
hex:    push af
        rrca
        rrca
        rrca
        rrca
        call .digit
        pop af
.digit: and 15
        add a,$90               ; to a letter or a figure
        daa
        adc a,$40
        daa
putc:   push hl
        ld hl,(PLACE)
        ld (hl),a
        inc hl
        ld (PLACE),hl
        pop hl
        out (PRINTER),a
        ret

; line C's keys in A, low for one that is down. The first five have an address line each, the others a code.
readline:
        ld hl,wires
        ld a,c
        add a,l
        ld l,a
        ld l,(hl)
        ld h,KEYS>>8
        ld a,c
        cp 8
        ld a,(hl)
        jr nz,.done
        out (MODE),a            ; F1's line
.done:  cpl
        ret

        align 16
wires:  db $01,$02,$04,$08,$10,$20,$40,$80,$A0,$C0,$E0
modes:  db 102,80,85,8,25,12,24,24,0,9,$20,9,0,0,0,40
t_title: db "GENIE III  RAM ",0
t_good: db "GOOD",0
t_fault: db "BAD",0
t_loops: db "  LOOPS ",0
t_disk: db "  DISK ",0
t_serial: db "  SERIAL ",0
t_clock: db "  CLOCK ",0
t_keys: db "  KEYS ",0
        include "../common/z80_ram_test.asm"
        include "../common/z80_loops.asm"
        include "../common/z80_matrix.asm"
