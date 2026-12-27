; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The part that the Orion-128's and the Orion-Pro's test ROMs share. What it writes:
;   line 0      the title
;   line 2      the first page's RAM, tested before anything is written
;   line 3      the pages of RAM, each tested, but for what the picture and this text need of the first
;   line 4      the user's port, which has nothing plugged in: what is written is read
;   line 5      the AY, if it is fitted, and three tones: the 8080's INTE, the port FF and the AY's
;   lines 6-9   what only this machine has
;   lines 12-15 the sixteen colours on sixteen others; the seven other modes of the picture go by before they stay
;   line 28     the keyboard's eight columns at port B, and then at port C
; Only instructions of the 8080, in the Z80's names, but for `extra`, which is the including program's.
RAM_END equ $F0
PICTURE equ $C000
COPY    equ $B000
CURSOR  equ $F000               ; the 1K that every page has
IDLE    equ $F010
SEEN    equ $F030
LOOK    equ $F050
COUNT   equ $F070
STACK   equ $F3F0
ROWS    equ 16
KEYS_AT equ 28*256
KEYBOARD equ $F400
USER    equ $F600
AY_DATA equ $F73E
AY_REGISTER equ $F73F
MODE    equ $F800
PAGE    equ $F900
PLACE   equ $FA00

        include "../common/ram8080.asm"
        ld sp,STACK
        push bc
        xor a
        ld (MODE),a
        ld (PLACE),a
        ld d,8                  ; each page keeps its own number if it is really there
.number: dec d
        ld a,d
        ld (PAGE),a
        ld ($8000),a
        or a
        jp nz,.number
        ld e,0                  ; E = how many are, D = 0 while they are good
        ld d,a
.page:  ld a,e
        ld (PAGE),a
        ld a,($8000)
        cp e
        jp nz,.pages
        push de
        ld h,RAM_FIRST
        ld b,RAM_END
        call region
        pop de
        jp z,.fine
        inc d
.fine:  inc e
        ld a,e
        cp 8
        jp nz,.page
.pages: xor a
        ld (PAGE),a
        push de
        call clear_copy
        ld a,$8A                ; the keyboard's columns out, its lines in
        ld (KEYBOARD+3),a

        ld hl,0
        ld (CURSOR),hl
        ld hl,title
        call print
        call say
        db 0,3,"PAGES ",0
        pop de
        ld a,e
        call hex
        ld a,' '
        call putc
        ld a,d
        or a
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
        db 0,4,"USER PORT ",0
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
        db 0,5,"AY: ",0
        ld hl,AY_REGISTER
        ld de,tones
.ay:    ld a,(de)               ; pairs of a register and its value, up to a number that isn't one
        inc de
        cp 16
        jp nc,.set
        ld (hl),a
        ld a,(de)
        inc de
        ld (AY_DATA),a
        jp .ay
.set:   ld (hl),0
        ld a,(hl)
        ld (hl),8
        cp $5A
        ld hl,t_fitted
        jp z,.fitted
        ld hl,t_none
.fitted: call print
        ld a,40
        call pause
        ld (AY_DATA),a          ; which is silence, as A is 0
        ld bc,200
.inte:  ei
        ld a,60
.high:  dec a
        jp nz,.high
        di
        ld a,60
.low:   dec a
        jp nz,.low
        dec bc
        ld a,b
        or c
        jp nz,.inte
        ld bc,400
.flip:  ld ($FF00),a
        ld a,30
.half:  dec a
        jp nz,.half
        dec bc
        ld a,b
        or c
        jp nz,.flip
        call extra

        ld a,1                  ; the colours are in the second page: green everywhere, and then a pair for each column
        ld (PAGE),a
        ld hl,PICTURE
        ld bc,$3002
.green: ld (hl),c
        inc l
        jp nz,.green
        inc h
        dec b
        jp nz,.green
        ld h,hi(PICTURE)
        ld d,0
.column: ld l,12*8
        ld b,32
.pair:  ld (hl),d
        inc l
        dec b
        jp nz,.pair
        ld a,d
        add a,$15
        ld d,a
        inc h
        ld a,h
        cp $F0
        jp nz,.column
        xor a
        ld (PAGE),a
        ld h,hi(PICTURE)
.stripes: ld l,12*8
        ld b,32
.stripe: ld (hl),$F0
        inc l
        dec b
        jp nz,.stripe
        inc h
        ld a,h
        cp $F0
        jp nz,.stripes
        ld e,8                  ; the modes 0 to 7, and 6 for good
        ld d,0
.mode:  ld a,d
        ld (MODE),a
        ld a,3
        call pause
        inc d
        dec e
        jp nz,.mode
        ld a,6
        ld (MODE),a

        call say
        db 0,26,"DONE",0
        include "../common/keys8080.asm"

; A times about 13 ms; A is 0 after it
pause:  push bc
.again: ld c,a
        ld a,6
.long:  ld b,0
.wait:  dec b
        jp nz,.wait
        dec a
        jp nz,.long
        ld a,c
        dec a
        jp nz,.again
        pop bc
        ret

look:   ld de,KEYBOARD+1
.port:  ld c,$FE
        ld b,8
.column: ld a,c
        ld (KEYBOARD),a
        ld a,(de)
        ld (hl),a
        inc hl
        ld a,c
        rlca
        ld c,a
        dec b
        jp nz,.column
        inc e
        ld a,e
        cp 3
        jp nz,.port
        ret

; the character with the pattern at HL, at line D and column E
glyph:  ld a,e
        add a,hi(PICTURE)
        ld b,a
        ld a,d
        add a,a
        add a,a
        add a,a
        ld c,a
        ld d,8
.row:   ld a,(hl)
        ld (bc),a
        inc hl
        inc c
        dec d
        jp nz,.row
        ret

t_fitted: db "FITTED",0
t_none: db "NONE",0
tones:  db 7,$3E,8,15,1,1,0,$5A,16
        include "../common/region8080.asm"
        include "../common/say8080.asm"
        include "../common/screen8080.asm"
        include "../common/text8080.asm"
        include "../common/font.asm"
