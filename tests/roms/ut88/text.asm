; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The part that the test ROMs of the Micro-80's family share: 2K in the place of the monitor, at F800. What it writes:
;   line 0      the title
;   lines 2-4   the RAM up to E000, the picture's memory and the RAM below the ROM, tested before anything is written
;   line 5      two tones, the second an octave higher
;   lines 6-8   what only this machine has
;   lines 10-12 the 128 characters, and then the same inverted: each is by the bit of the cell after it
;   line 26     the keyboard's eight lines and its three shift keys, in hexadecimal
; The program that includes this gives the ports (KEY_A, KEY_B, KEY_C, KEY_CONTROL, SPEAKER), the speaker's bit (LOUD), the
; pages PICTURE_FIRST and SYSTEM_FIRST, the title and `extra`. Only instructions of the 8080, in the Z80's names.
RAM_FIRST equ 0
RAM_END equ $E0
CELLS   equ $E800
CURSOR  equ $DE00
IDLE    equ $DE10
SEEN    equ $DE30
LOOK    equ $DE50
TICKS   equ $DE70
ROWS    equ 9
KEYS_AT equ 26*256
STACK   equ $DF00

        org $F800
        jp start                ; the ROM is at 0 until the first read from here
start:  include "../common/ram8080.asm"
        ld sp,STACK
        push bc
        ld h,PICTURE_FIRST
        ld b,$F0
        call region
        push af
        ld h,SYSTEM_FIRST
        ld b,$F8
        call region
        push af
        ld hl,CELLS
.clear: ld (hl),' '
        inc hl
        ld a,h
        cp $F0
        jp nz,.clear
        ld a,$8B                ; the keyboard's lines out, the keys in
        out (KEY_CONTROL),a

        ld hl,0
        ld (CURSOR),hl
        ld hl,title
        call print
        call say
        db 0,3,"PICTURE'S RAM ",0
        pop hl                  ; the system RAM's result
        pop af
        push hl
        call verdict
        call say
        db 0,4,"SYSTEM RAM ",0
        pop af
        call verdict
        call say
        db 0,2,"RAM TO ",0
        pop bc
        ld a,b
        call hex
        ld a,' '
        call putc
        ld a,c
        or a
        call verdict

        call say
        db 0,5,"SOUND: TWO TONES",0
        ld bc,120
        ld e,80
        call tone
        ld bc,240
        ld e,40
        call tone
        call extra

        ld hl,CELLS+10*64
.set:   ld a,l
        and $7F
        ld (hl),a
        inc l
        jp nz,.set              ; lines 10 and 11 end the page, as line 12 begins one
        inc h
        ld a,$80
.inverse: ld b,a
        and $7F
        ld c,a
        ld (hl),c
        ld d,h                  ; its bit, 2K below, unless that is this memory again
        ld e,l
        ld a,h
        sub 8
        ld h,a
        ld (hl),$80
        ld a,(de)
        ex de,hl
        cp c
        jp z,.separate
        ld (hl),b
.separate: inc hl
        ld a,b
        inc a
        jp nz,.inverse

        call say
        db 0,24,"DONE",0
        include "../common/keys8080.asm"

; BC waves, each half E turns long
tone:   ld a,LOUD
        out (SPEAKER),a
        ld d,e
.high:  dec d
        jp nz,.high
        xor a
        out (SPEAKER),a
        ld d,e
.low:   dec d
        jp nz,.low
        dec bc
        ld a,b
        or c
        jp nz,tone
        ret

look:   ld c,$FE
        ld b,8
.line:  ld a,c
        out (KEY_A),a
        in a,(KEY_B)
        ld (hl),a
        inc hl
        ld a,c
        rlca
        ld c,a
        dec b
        jp nz,.line
        in a,(KEY_C)
        ld (hl),a
        ret

; A at the cursor
putc:   push af
        push bc
        push de
        push hl
        ld c,a
        ld hl,(CURSOR)
        ex de,hl                ; D = line, E = column
        ld l,d
        ld h,0
        add hl,hl
        add hl,hl
        add hl,hl
        add hl,hl
        add hl,hl
        add hl,hl
        ld d,hi(CELLS)
        add hl,de
        ld (hl),c
        ld hl,(CURSOR)
        inc l
        ld (CURSOR),hl
        pop hl
        pop de
        pop bc
        pop af
        ret

        include "../common/region8080.asm"
        include "../common/say8080.asm"
        include "../common/text8080.asm"
