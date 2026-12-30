; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The part that the Specialist's and the Specialist MX's test ROMs share. What it writes:
;   line 0      the title
;   line 2      the RAM to C000, the picture's too, tested before anything is written
;   line 3      the user's port, which has nothing plugged in: what is written is read
;   line 4      two tones from port C
;   lines 5-9   what only this machine has
;   lines 12-15 its colours
;   line 28     the twelve columns of the keyboard; bit 1 is the shift key, which has a line of its own
; The program that includes this gives PPI, USER, the title, `extra` and `bars`. Only instructions of the 8080.
RAM_FIRST equ 0
RAM_END equ $C0
PICTURE equ $9000
COPY    equ $8000
CURSOR  equ $8F00
IDLE    equ $8F10
SEEN    equ $8F30
LOOK    equ $8F50
STACK   equ $8F00
ROWS    equ 12
KEYS_AT equ 28*256

        include "../common/ram8080.asm"
        ld sp,STACK
        push bc
        ld h,hi(PICTURE)        ; it is written again now that the colour is known: white on black
        ld b,$C0
        call region
        call clear_copy
        ld a,$82                ; the columns out, the lines in
        ld (PPI+3),a

        ld hl,0
        ld (CURSOR),hl
        ld hl,title
        call print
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
        db 0,3,"USER PORT ",0
        ld a,$5A
        ld (USER),a
        cpl
        ld (USER+1),a
        ld hl,USER
        ld a,(hl)
        inc hl
        add a,(hl)
        inc a
        call verdict

        call say
        db 0,4,"SOUND",0
        ld bc,200
        ld e,60
        call tone
        ld bc,400
        ld e,30
        call tone
        call extra
        ld hl,PICTURE+12*8
        call bars
        call say
        db 0,26,"DONE",0
        include "../common/keys8080.asm"

; BC waves, each half E turns long
tone:   ld a,$20
        ld (PPI+2),a
        ld d,e
.high:  dec d
        jp nz,.high
        xor a
        ld (PPI+2),a
        ld d,e
.low:   dec d
        jp nz,.low
        dec bc
        ld a,b
        or c
        jp nz,tone
        ret

; eight columns of 32 lines, half of them lit, from HL; after it HL is the next column's
stripe: ld b,32
.next:  ld (hl),$F0
        inc l
        dec b
        jp nz,.next
        ld l,12*8
        inc h
        ret

look:   ld a,$0F
        ld (PPI+2),a
        ld c,$FE
        ld b,8
.first: ld a,c
        ld (PPI),a
        ld a,(PPI+1)
        ld (hl),a
        inc hl
        ld a,c
        rlca
        ld c,a
        dec b
        jp nz,.first
        ld a,$FF
        ld (PPI),a
        ld c,$0E
        ld b,4
.others: ld a,c
        and $0F
        ld (PPI+2),a
        ld a,(PPI+1)
        ld (hl),a
        inc hl
        ld a,c
        rlca
        or 1
        ld c,a
        dec b
        jp nz,.others
        ret

        include "../common/columns8080.asm"
        include "../common/region8080.asm"
        include "../common/say8080.asm"
        include "../common/screen8080.asm"
        include "../common/text8080.asm"
        include "../common/font.asm"
