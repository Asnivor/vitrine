; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The part that the family's test ROMs share. What it writes:
;   line 0      the title
;   line 2      the RAM below the ROM or the picture, tested before anything is written
;   line 3      the picture's RAM
;   line 4      the RAM under the ROM, which only some have: this program copies itself there and goes on in the copy
;   lines 6-14  `extra`, the including program's
;   lines 20-23 the sixteen pairs of colours that two lines can have, dim and blinking ones on a television
;   line 28     the keyboard
; Only instructions of the 8080, in the Z80's names.
RAM_FIRST equ 0
PICTURE equ $C000
LINE    equ 64                  ; bytes, 48 of them seen, six dots in each
COPY    equ $2000
CURSOR  equ $2800
SOUND   equ $2802
UNDER   equ $2803
SMALL   equ $2804               ; IN n; RET and OUT n; RET, made there
IDLE    equ $2810
SEEN    equ $2830
LOOK    equ $2850
STACK   equ $2FF0
KEYS_AT equ 28*256
BOARD   equ $84                 ; the motherboard's 8255
ROM_OUT equ 8                   ; its port C's bit 4, off and on
ROM_IN  equ 9

        jp start
start:  ld hl,.out              ; the write that ends the reset takes this ROM away on some, so the next few instructions
.copy:  ld a,(hl)               ; are put in the RAM behind it, where a write always goes
        ld (hl),a
        inc hl
        ld a,l
        cp lo(.past)
        jp nz,.copy
.out:   ld a,$82                ; ports A and C out, B in
        out (BOARD+3),a
        ld a,ROM_IN
        out (BOARD+3),a
.past:
        include "../common/ram8080.asm"
        ld sp,STACK
        push bc
        ld hl,BASE              ; all of this 4K under itself
main:
.copy:  ld a,(hl)
        ld (hl),a
        inc hl
        ld a,h
        cp hi(BASE)+$10
        jp nz,.copy
        ld a,ROM_OUT
        out (BOARD+3),a
        ld hl,UPPER*256
        ld a,(hl)
        cpl
        ld (hl),a
        cp (hl)
        ld a,2
        jp nz,.under            ; there is none
        ld h,UPPER
        ld b,UPPER_END
        call region
.under: ld (UNDER),a
        ld a,ROM_IN
        out (BOARD+3),a
        ld h,hi(PICTURE)
        ld b,PICTURE_END
        call region
        push af
        ld hl,PICTURE           ; what is behind the ROM too
        xor a
.clear: ld (hl),a
        inc l
        jp nz,.clear
        inc h
        jp nz,.clear
        call clear_copy

        ld hl,0
        ld (CURSOR),hl
        ld hl,title
        call print
        call say
        db 0,3,"PICTURE RAM ",0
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
        db 0,4,"RAM UNDER THE ROM: ",0
        ld a,(UNDER)
        cp 2
        ld hl,t_none
        jp z,.none
        or a
        call verdict
        jp .bars
.none:  call print

.bars:  ld hl,PICTURE+20*8*LINE
        ld c,16                 ; pairs of lines
.pair:  ld b,0                  ; the pair of colours: this line's, the next one's
.upper: ld a,b
        and 12
        rlca
        rlca
        rlca
        rlca
        or $3F
        ld (hl),a
        inc hl
        ld (hl),a
        inc hl
        inc b
        ld a,b
        cp 16
        jp nz,.upper
        ld de,LINE-32
        add hl,de
        ld b,0
.lower: ld a,b
        and 3
        rrca
        rrca
        or $3F
        ld (hl),a
        inc hl
        ld (hl),a
        inc hl
        inc b
        ld a,b
        cp 16
        jp nz,.lower
        add hl,de
        dec c
        jp nz,.pair
        call extra
        call say
        db 0,26,"DONE",0
        include "../common/keys8080.asm"

; A fiftieths of a second, near enough
pause:  push bc
        ld b,a
.next:  ld c,0
.wait:  ex (sp),hl
        ex (sp),hl
        ex (sp),hl
        ex (sp),hl
        ex (sp),hl
        ex (sp),hl
        dec c
        jp nz,.wait
        dec b
        jp nz,.next
        pop bc
        ret

glyph:  ld a,d
        add a,a
        add a,hi(PICTURE)
        ld d,a
        ld b,8
.row:   ld a,(hl)
        inc hl
        ld (de),a
        ld a,e
        add a,LINE
        ld e,a
        jp nc,.same
        inc d
.same:  dec b
        jp nz,.row
        ret
t_none: db "NONE",0

        include "../common/region8080.asm"
        include "../common/text8080.asm"
        include "../common/say8080.asm"
        include "../common/screen8080.asm"
font_first equ 32
font:   font 8, narrow, mirror
