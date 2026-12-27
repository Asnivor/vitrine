; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Luxor ABC 80, 16K, with the 2K of the extended BASIC and the TKN80 card's two quarters after
; it. It tests the RAM, the card's and the picture's; says which ROMs it sees; tries the PIO's port B; counts loops between two
; of the frame's interrupts; shows the characters, the blocks and the blinking cursor, and with the card both widths; plays the
; SN76477's oscillators, noise and envelopes; and writes down the codes that the keyboard's interrupt brings.
        cpu z80
NARROW  equ $03                 ; read: the card's 40 columns
WIDE    equ $04                 ; and its 80
SOUND   equ $06
KEYDATA equ $38                 ; the PIO's A
KEYCTL  equ $39
PORTB   equ $3A
PORTBCTL equ $3B
VARS    equ $C000
COLUMNS equ VARS+8              ; 40, or 80 with the card
VECTOR  equ $C020
REPORT  equ $C040
STACK   equ $C800
KEYLINES equ 1

        org $0000
        di
        xor a
        ld i,a
        ld sp,$8000             ; the frame's interrupt can't be kept out: its stack is in the picture
        ld a,$40
        out (PORTB),a
        ld d,$C0
        ld c,$40
        ld ix,tested
        jp ram_test

        org $0066               ; a frame
        ex af,af'
        ld a,i                  ; not while the RAM is tested
        jr z,.back
        push hl
        ld hl,TICKS
        inc (hl)
        pop hl
.back:  ex af,af'
        retn

tested: ld sp,STACK
        ld a,hi(VECTOR)
        ld i,a
        ld a,e
        push af
        ld ix,.picture          ; the picture's: 1K, or the card's 2K
        ld de,$5800
        ld a,$5A
        ld (de),a
        ld a,(de)
        cp $5A
        ld d,$58
        ld c,8
        ld a,80
        jr z,.card
        ld d,$7C
        ld c,4
        ld a,40
.card:  push af
        jp ram_test
.picture:
        pop af
        ld (COLUMNS),a
        ld a,e
        push af
        in a,(WIDE)             ; without a card nothing happens
        ld hl,REPORT
        ld (RPTR),hl
        call clear
        ld hl,t_title
        call print
        pop bc
        ld a,b
        or a
        call verdict
        ld hl,t_ram
        call print
        pop af
        or a
        call verdict
        ld hl,t_more            ; 16K more?
        call print
        ld hl,$8000
        ld (hl),$5A
        ld a,(hl)
        cp $5A
        jr z,.there
        ld hl,t_none
        call print
        jr .roms
.there: ld d,$80
        ld c,$40
        ld ix,.tested
        jp ram_test
.tested:
        ld a,e
        or a
        call verdict
.roms:  ld hl,t_roms
        call print
        ld hl,$2000             ; the card's own there while it shows 80 columns
        call print
        ld a,($5000)
        cp 'E'
        ld hl,$5000
        call z,print

        ld a,$CF                ; the PIO's B: all of it by the bit
        out (PORTBCTL),a
        ld a,$87
        out (PORTBCTL),a
        ld a,$07
        out (PORTBCTL),a
        ld hl,t_pio
        call print
        ld a,$40                ; the tape's latch is held
        out (PORTB),a
        in a,(PORTB)
        and $C7                 ; its own output, the latch, the serial inputs
        cp $C7
        call verdict
        ld hl,t_loops
        call print
        call count_loops

        ld hl,t_letters
        call print
        ld a,32                 ; the characters
.letter: push af
        call putscr
        pop af
        inc a
        cp 128
        jr nz,.letter
        ld a,13
        call putscr
        ld a,$17                ; the same as blocks
        call putscr
        ld a,32
.block: push af
        call putscr
        pop af
        inc a
        cp 128
        jr nz,.block
        ld a,$07
        call putscr
        ld hl,t_cursor
.blink: ld a,(hl)
        inc hl
        or a
        jr z,.sound
        or $80
        call putscr
        jr .blink

.sound: ld hl,sounds
        ld c,(hl)
.next:  inc hl
        ld a,(hl)
        out (SOUND),a
        ld b,8
        call wait
        dec c
        jr nz,.next
        in a,(NARROW)
        ld b,20
        call wait
        in a,(WIDE)
        ld b,5
        call wait

        ld hl,17<<8
        ld (CURSOR),hl
        ld hl,t_done
        call print
        im 2                    ; the keyboard: an interrupt when bit 7 rises
        ld hl,key
        ld (VECTOR),hl
        ld a,lo(VECTOR)
        out (KEYCTL),a
        ld a,$CF
        out (KEYCTL),a
        ld a,$FF
        out (KEYCTL),a
        ld a,$B7
        out (KEYCTL),a
        ld a,$7F
        out (KEYCTL),a
        ei
.for_ever:
        halt
        jr .for_ever

key:    push af
        push hl
        in a,(KEYDATA)
        and $7F
        call hex
        pop hl
        pop af
        ei
        reti

clear:  ld hl,$7C00
        ld bc,$0400
        ld a,(COLUMNS)
        cp 40
        jr z,.on
        ld hl,$5800
        ld bc,$0800
.on:    ld (hl),' '
        inc hl
        dec bc
        ld a,b
        or c
        jr nz,.on
        ld (CURSOR),bc
        ret

; Eight rows of every third are 128 bytes apart, or 256
putscr: push hl
        push de
        push bc
        cp 13
        jr z,.new
        ld c,a
        ld a,(COLUMNS)
        ld b,a
        ld hl,(CURSOR)
        ld a,h
        and 7
        ld d,a
        ld e,0                  ; 256 each
        ld a,b
        cp 80
        jr z,.wide
        srl d
        rr e
        ld a,d
        add a,$7C
        jr .third
.wide:  ld a,d
        add a,$58
.third: ld d,a
        ld a,h
        rrca
        rrca
        rrca
        and 3
        jr z,.first
        ld h,a
        ld a,e
.add:   add a,b
        dec h
        jr nz,.add
        ld e,a
.first: ld a,l
        add a,e
        ld e,a
        ld a,c
        ld (de),a
        ld hl,(CURSOR)
        inc l
        ld a,l
        cp b
        jr nz,.done
.new:   ld hl,(CURSOR)
        ld l,0
        inc h
.done:  ld (CURSOR),hl
        pop bc
        pop de
        pop hl
        ret

read_line: xor a                ; z80_report's own keys aren't used
at_line: ret
key_wanted: db 0

t_title: db "TEST ROM - ABC 80",13,"PICTURE ",0
t_ram:  db ", RAM ",0
t_more: db ", MORE ",0
t_none: db "NONE",0
t_roms: db 13,"ROMS ",0
t_pio:  db 13,"PIO ",0
t_loops: db ", LOOPS ",0
t_letters: db 13,13,0
t_cursor: db "CURSOR",0
t_done: db "DONE ",0
; bit 0 low sounds; 1 and 2 the oscillator's voltage and what drives it, 3 to 5 the mixer, 6 and 7 the envelope
sounds: db 14, $00,$02,$04,$06,$08,$10,$18,$20,$28,$01,$40,$01,$80,$01

        include "../common/z80_ram_test.asm"
        include "../common/z80_report.asm"
        include "../common/z80_wait.asm"

        org $2000
        db "BASIC ",0
        org $4000               ; the extended BASIC
        db "EXTENDED ",0
        org $4800               ; the card's, in the place of the third ROM's first quarter
        db "TKN80 ",0
        ds $400-7,$FF
