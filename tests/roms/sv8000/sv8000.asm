; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own cartridge for the Super Vision 8000. It draws what it finds:
;   the 1K of RAM and the 4K of video RAM, tested without using any of it
;   the characters, plain and inverse, and all 128 codes with bit 7 clear
;   the eight graphics modes in both colour sets, and text in the second
;   the AY-3-8910's three tones, one after the other with the modes
;   the keypads' three rows and the discs, bit 7 to 0, 1 = pressed, each kept once it has been seen
        cpu z80
PORTA   equ $80
PORTB   equ $81
PORTC   equ $82
CONTROL equ $83
DATA    equ $C0
ADDRESS equ $C1
TICKS   equ $8000
SEEN    equ $8001               ; four bytes
REPORT  equ $8100               ; the text's page
SCREEN  equ $C000
STACK   equ $8400

        org $0000
        di
        im 1
        ld a,$92                ; A and B in, C out
        out (CONTROL),a
        ld a,$FF
        out (PORTC),a
        ld a,7                  ; tones alone, and port A out
        out (ADDRESS),a
        ld a,$78
        out (DATA),a
        jp start

        org $0038
        push af
        ld a,(TICKS)
        inc a
        ld (TICKS),a
        pop af
        ei
        reti

start:  ld hl,$8000             ; every byte gets its address's bytes together, then the opposite
        ld bc,$0400
        ld ix,.video
        jp test
.video: jr nz,.tested
        ld hl,$C000
        ld bc,$1000
        ld ix,.tested
        jp test
.tested:
        ld sp,STACK
        ld de,FAULT
        jr nz,.told
        ld de,GOOD
.told:  push de
        ld hl,$8000             ; and clear what isn't the stack
        ld de,$8001
        ld bc,$03DF
        ld (hl),0
        ldir
        ld hl,REPORT
        ld de,REPORT+1
        ld bc,$01FF
        ld (hl),' '
        ldir
        ld hl,TITLE
        ld de,REPORT+4
        call print
        pop hl
        ld de,REPORT+$24
        call print
        ld hl,REPORT+$60        ; the 128 codes
        xor a
.codes: ld (hl),a
        inc hl
        inc a
        cp 128
        jr nz,.codes
        ld a,$A0                ; and 32 inverse ones
.inverse:
        ld (hl),a
        inc hl
        inc a
        cp $C0
        jr nz,.inverse
        ei

page:   xor a                   ; text, in the first colours
        call mode
        call show
        ld b,60
        call wait
        ld a,$02                ; and in the second
        call mode
        ld b,8
        call wait
        ld hl,SCREEN            ; a pattern for the graphics
        ld de,0
.fill:  ld a,l
        rlca
        xor h
        ld (hl),a
        inc hl
        inc de
        ld a,d
        cp $0C
        jr nz,.fill
        ld c,$08
.modes: ld a,c
        call mode
        call tone
        ld b,6
        call wait
        ld a,c
        xor $02
        ld c,a
        call mode
        ld b,6
        call wait
        ld a,c
        xor $02
        add a,$10
        ld c,a
        cp $88
        jr nz,.modes
        jr page

mode:   push af                 ; what port A of the AY gets
        ld a,14
        out (ADDRESS),a
        pop af
        out (DATA),a
        ret

tone:   ld a,c                  ; a channel by the mode, louder with it
        rrca
        rrca
        rrca
        rrca
        and 7
        ld d,a
.third: cp 3
        jr c,.channel
        sub 3
        jr .third
.channel:
        ld e,a
        ld b,8
.quiet: ld a,b
        out (ADDRESS),a
        xor a
        out (DATA),a
        inc b
        ld a,b
        cp 11
        jr nz,.quiet
        ld a,e
        add a,8
        out (ADDRESS),a
        ld a,d
        add a,8
        out (DATA),a
        ld a,e
        add a,a
        out (ADDRESS),a
        ld a,d
        cpl
        out (DATA),a
        ret

wait:   push bc                 ; B pictures, reading the keys in each
.one:   call keys
        ld a,(TICKS)
        ld e,a
.same:  ld a,(TICKS)
        cp e
        jr z,.same
        djnz .one
        pop bc
        ret

keys:   push bc
        ld hl,SEEN
        ld d,$FE
        ld b,3
.row:   ld a,d
        out (PORTC),a
        in a,(PORTB)
        call note
        rlc d
        djnz .row
        in a,(PORTA)
        call note
        ld hl,SEEN
        ld de,REPORT+$140
        ld b,4
.line:  ld c,(hl)
        inc hl
        push bc
        ld b,8
.bit:   rl c
        ld a,'0'
        adc a,0
        ld (de),a
        inc de
        djnz .bit
        ld a,e
        add a,24
        ld e,a
        ld a,d
        adc a,0
        ld d,a
        pop bc
        djnz .line
        pop bc
        ret
note:   cpl
        or (hl)
        ld (hl),a
        inc hl
        ret

show:   push bc
        ld hl,REPORT
        ld de,SCREEN
        ld bc,$0200
        ldir
        pop bc
        ret

print:  ld a,(hl)
        or a
        ret z
        ld (de),a
        inc hl
        inc de
        jr print

test:   ld d,h                  ; HL, BC bytes, back to IX, Z = good
        ld e,l
        exx
        ld hl,0
        exx
.pass:  ld h,d
        ld l,e
        exx
        ld b,l
        exx
.write: ld a,h
        xor l
        exx
        xor b
        exx
        ld (hl),a
        inc hl
        ld a,h
        sub d
        cp b
        jr nz,.write
        ld h,d
        ld l,e
.read:  ld a,h
        xor l
        exx
        xor b
        exx
        cp (hl)
        jr nz,.done
        inc hl
        ld a,h
        sub d
        cp b
        jr nz,.read
        exx
        ld a,l
        cpl
        ld l,a
        or a
        exx
        jr nz,.pass
.done:  jp (ix)

TITLE:  db "SUPER VISION 8000",0
GOOD:   db "RAM GOOD",0
FAULT:  db "RAM FAULT",0
