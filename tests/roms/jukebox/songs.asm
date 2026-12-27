; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Music of our own for the Jukebox's test, as an .ay file: a Spectrum's song with the AY and the beeper, one that has
; interrupts of its own and measures the processor by them, and an Amstrad CPC's, which the player changes its clock for. Each looks first at what the file says the
; registers and the stack are to be, and writes what it finds at REPORT. The songs' memory is the file's own bytes, at the
; places that they have here.
        cpu z80
REPORT  equ $9000
COUNT   equ $9100
TABLE   equ $9200

        org $8000
        db "ZXAYEMUL",3,3
        dwbe 0
        dwbe author-$
        dwbe about-$
        db 2,0                  ; three songs, from the first
        dwbe songs-$
songs:  dwbe name1-$, data1-$
        dwbe name3-$, data3-$
        dwbe name2-$, data2-$
data1:  db 0,1,2,3
        dwbe 200,50
        db $12,$34
        dwbe points1-$, blocks-$
data2:  db 0,1,2,3
        dwbe 200,50
        db $12,$34
        dwbe points2-$, blocks-$
data3:  db 0,1,2,3
        dwbe 0,0
        db $12,$34
        dwbe points3-$, blocks-$
points1: dwbe $8F00,first,first_tick
points2: dwbe $8F00,second,second_tick
points3: dwbe $8F00,third,0
blocks: dwbe code,code_end-code,code-$, 0
author: db "Vitrine",0
about:  db "For its own tests",0
name1:  db "Spectrum",0
name2:  db "CPC",0
name3:  db "Its own interrupts",0

code:
first:  call registers
        ld hl,t_first
        jr say
second: call registers
        ld b,$F4                ; the first port says which machine it is
        out (c),c
        ld hl,t_second
        jr say
third:  call registers
        ld hl,t_third
        call say
        ld hl,TABLE
        ld (hl),lo(third_tick)
        inc hl
        ld (hl),hi(third_tick)
        ld a,hi(TABLE)
        ld i,a
        ld hl,$9300             ; the bus is all ones
        ld a,$93
.fill:  ld (TABLE+$FF),a
        ld (TABLE+$100),a
        ld a,$C3
        ld ($9393),a
        ld hl,third_tick
        ld ($9394),hl
        im 2
        ei
        halt
.again: ld hl,0
        ld a,(COUNT)
        ld b,a
.loop:  inc hl
        ld a,(COUNT)
        cp b
        jr z,.loop
        ld a,h
        call .hex
        ld (REPORT+32),de
        ld a,l
        call .hex
        ld (REPORT+34),de
        jr .again
.hex:   push af                 ; two digits to E and D
        rrca
        rrca
        rrca
        rrca
        call .digit
        ld e,a
        pop af
        call .digit
        ld d,a
        ret
.digit: and 15
        add a,'0'
        cp '9'+1
        ret c
        add a,7
        ret

say:    ld de,REPORT
.next:  ld a,(hl)
        ld (de),a
        inc hl
        inc de
        or a
        jr nz,.next
        ret

; a byte of FAULT for each that isn't $12 or $34 in every pair, and the stack where it was put
registers:
        push af
        ex af,af'
        push af
        ex af,af'
        push bc
        push de
        push hl
        push ix
        push iy
        exx
        push bc
        push de
        push hl
        ld hl,0
        add hl,sp
        ld b,10
        ld c,0
.pair:  ld a,(hl)
        inc hl
        cp $34
        jr nz,.bad
.half:  ld a,(hl)
        inc hl
        cp $12
        jr z,.good
.bad:   inc c
.good:  djnz .pair
        ld a,c
        ld hl,20
        add hl,sp
        ld sp,hl
        or a
        ret z
        ld a,'='
        ld (REPORT+47),a
        ld hl,t_fault
        ld de,REPORT+48
        ld bc,5
        ldir
        ret

; every eighth interrupt the next line of the tune, and with some of them the beeper
first_tick:
        call next
        ret nc
.write: ld a,(hl)
        inc hl
        cp $FF
        ret z
        cp $FE
        jr z,.beep
        ld bc,$FFFD
        out (c),a
        ld b,$BF
        ld a,(hl)
        inc hl
        out (c),a
        jr .write
.beep:  ld c,(hl)
        inc hl
        ld e,60
.wave:  ld a,$10
        out ($FE),a
        ld b,c
.high:  djnz .high
        xor a
        out ($FE),a
        ld b,c
.low:   djnz .low
        dec e
        jr nz,.wave
        jr .write

second_tick:
        call next
        ret nc
.write: ld a,(hl)
        inc hl
        cp $FF
        ret z
        cp $FE
        jr z,.skip
        ld b,$F4
        out (c),a
        ld bc,$F6C0
        out (c),c
        ld bc,$F600
        out (c),c
        ld b,$F4
        ld a,(hl)
        inc hl
        out (c),a
        ld bc,$F680
        out (c),c
        ld bc,$F600
        out (c),c
        jr .write
.skip:  inc hl
        jr .write

third_tick:
        push af
        push bc
        push de
        push hl
        call first_tick
        pop hl
        pop de
        pop bc
        pop af
        ei
        ret

next:   ld hl,COUNT             ; the carry and HL: a line of the tune
        ld a,(hl)
        inc (hl)
        ld c,a
        and 7
        ret nz
        ld a,c
        rrca
        rrca
        rrca
        and 7
        add a,a
        ld e,a
        ld d,0
        ld hl,tune
        add hl,de
        ld a,(hl)
        inc hl
        ld h,(hl)
        ld l,a
        scf
        ret
tune:   dw .a,.b,.c,.d,.e,.f,.g,.h
.a:     db 7,$3E,0,$FC,1,0,8,15,$FF
.b:     db 7,$3C,2,$D4,3,0,9,12,$FF
.c:     db 7,$38,4,$F8,5,1,10,10,$FF
.d:     db 8,0,9,0,10,0,$FE,40,$FE,60,$FF
.e:     db 7,$37,6,5,8,13,$FF
.f:     db 7,$3E,8,16,11,$20,12,3,13,14,$FF
.g:     db 13,8,0,$7E,$FF
.h:     db 7,$3F,8,0,13,0,$FE,90,$FF

t_first: db "SPECTRUM SONG",0
t_second: db "CPC SONG",0
t_third: db "OWN INTERRUPTS, LOOPS",0
t_fault: db "FAULT"
code_end:
