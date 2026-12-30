; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Lobo MAX-80, in its 512 bytes. It tests both of the 64K banks above the first 4K, goes on from a
; copy of itself in RAM, as the characters' RAM takes the ROM's place; makes letters of three dots by five, and patterns for
; the tall characters; counts loops between the heartbeat's interrupts; tries the disk controller; beeps, and
; shows the keyboard. Its text is only on the screen. All of the devices are in memory.
        cpu z80
VIDEO   equ $07DC               ; 2 the characters' RAM at 0, 1 its tall half, or alone the screen's second half; 3 wide
CRTC    equ $07E0               ; read: the heartbeat is over
DISK    equ $07EC
BEEP    equ $07F8
PIO     equ $07FC               ; A: 7-6 the upper half's 32K, 5-4 the lower's. Its control follows
SCREEN  equ $0C00
VARS    equ $2000
TICKS   equ VARS
PLACE   equ VARS+2
HELD    equ VARS+32
STACK   equ $3000
LINES   equ 8

        org $1000               ; where the copy runs; the first part runs at 0
        di
        ld hl,PIO
        ld (hl),$40
        inc l
        ld (hl),$0F
        ld de,$1000
        ld c,$F0
        ld ix,.first-$1000
        jp ram_test-$1000
.first: ld a,e
        ex af,af'
        ld a,$E0
        ld (PIO),a
        ld de,$1000
        ld ix,.second-$1000
        jp ram_test-$1000
.second: ld a,$40
        ld (PIO),a
        ex af,af'
        or e
        ld hl,0
        ld de,$1000
        ld bc,$0200
        ldir
        jp main

main:   ld sp,STACK
        push af
        ld hl,modes
        ld bc,$0A00
.mode:  ld a,c
        ld (CRTC),a
        ld a,(hl)
        ld (CRTC+1),a
        inc hl
        inc c
        djnz .mode
        ld bc,$02FF             ; the screen's second half has all the characters
        ld h,0
        call fill
        ld b,6                  ; tall ones
        ld h,0
        call fill
        ld bc,$0400             ; short ones, first none
        ld h,c
        call fill
        ld hl,letters
        ld de,'0'*8
.letter: ld c,(hl)
        inc hl
        ld b,(hl)
        inc hl
        push hl
        ld h,b
        ld l,c
        add hl,hl
        ld c,5
.line:  xor a
        ld b,3
.dot:   add hl,hl
        rla
        add a,a                 ; dots of two
        djnz .dot
        ld b,a
        add a,a
        or b
        ld (de),a
        inc e
        dec c
        jr nz,.line
        ld a,e
        add a,3
        ld e,a
        cp $D0
        jr nz,.next
        ld de,'A'*8
.next:  pop hl
        ld a,l
        cp letters_end&$FF
        jr nz,.letter
        ld hl,SCREEN
        ld (PLACE),hl
        ld b,l                  ; C is 0 still
        call fill
        ld hl,isr
        ld ($20FE),hl
        ld a,$20
        ld i,a
        im 2
        ei

        ld hl,t_title
        call print
        pop af
        call verdict
        call count_loops
        ld a,' '
        call putc
        ld hl,DISK+1
        ld (hl),$55
        inc l
        ld (hl),$AA
        ld b,l
.wait:  djnz .wait
        ld a,(hl)
        dec l
        add a,(hl)
        inc a
        call verdict
        ld (BEEP),a
        jp matrix

; 1K at H * 256: B goes to the video latch, C is the bits of the pattern
fill:   ld a,b
        ld (VIDEO),a
        ld l,0
.byte:  ld a,l
        xor h
        and c
        ld (hl),a
        inc hl
        ld a,h
        and 3
        or l
        jr nz,.byte
        ret
isr:    push af
        ld a,(TICKS)
        inc a
        ld (TICKS),a
        ld a,(CRTC)
        pop af
        ei
        ret

verdict: ld hl,t_good
        jr z,print
        ld hl,t_fault
        jr print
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
        ret

readline:
        ld a,c
        ld hl,$0801
        inc a
        jr .select
.next:  add hl,hl
        ld h,8
.select: dec a
        jr nz,.next
        ld a,(hl)
        cpl
        ret

modes:  db 119,80,90,8,25,4,24,25,0,9
t_title: db "80 ",0
t_good: db "G00D ",0
t_fault: db "BAD ",0
        include "../common/z80_ram_test.asm"
        include "../common/z80_loops.asm"
        include "../common/z80_matrix.asm"
letters:                        ; five lines of three dots in a word. There is no room for more, so GOOD has noughts
        dw $7B6F,$2C97,$73E7,$72CF,$5BC9,$79CF,$79EF,$7292,$7BEF,$7BCF  ; 0 to 9
        dw $2BED,$6BAE,$3923,$6B6E,$79A7,$79A4,$396B  ; A to G
letters_end:
