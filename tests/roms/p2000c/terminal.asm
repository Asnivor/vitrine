; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the P2000C's terminal, 8K, and the letters for its character ROM behind it. It tests its RAM,
; sets up the 6845, the timers and the serial chip, shows the attributes, the two kinds of graphics and the speaker, and is
; a plain terminal from then on: it writes what the main board sends and sends the place of each key that goes down.
        cpu z80
CTC     equ $00
SERIAL  equ $40                 ; and its commands and status: bit 5 lets the main board send
CRTC    equ $80
OUTPUT  equ $C0                 ; and the picture's blanking, bit 5
SCREEN  equ $B800
LOOKS   equ $F800               ; an attribute for each character
DRAWING equ $C000
PLAIN   equ $0D
WIDTH   equ 80
WRAP    equ 78
CELLS   equ 1920
VARS    equ $A000
CURSOR  equ VARS
COLUMN  equ VARS+2
HELD    equ $A100               ; for each key, the pictures until it counts as up
KEYS    equ 150
VECTORS equ $A200
STACK   equ $AF00

        org $0000
        di
        ld a,$10                ; the attributes are left alone
        out (OUTPUT),a
        ld d,$80
        ld c,$80
        ld ix,.tested
        jp ram_test
.tested:
        ld sp,STACK
        ld a,e
        push af
        ld hl,LOOKS
        ld de,LOOKS+1
        ld bc,$7FF
        ld (hl),PLAIN
        ldir
        ld hl,shape+15
        ld b,16
.shape: ld a,b
        dec a
        out (CRTC),a
        ld a,(hl)
        dec hl
        out (CRTC+1),a
        djnz .shape
        call clear
        ld hl,t_title
        call print
        pop af
        call verdict
        call newline

; ---- the attributes: one byte each, beside the character's ----
        ld hl,t_looks
        call print
        ld hl,looks
        ld de,LOOKS+2*WIDTH
.look:  ld a,(hl)
        inc hl
        or a
        jr z,.looks
        ld b,8
.eight: ld (de),a
        inc de
        djnz .eight
        jr .look
.looks: ld hl,SCREEN            ; the latch: what a character is read with goes to the one that is written
        ld a,$08
        out (OUTPUT),a
        ld a,(SCREEN+2*WIDTH)
        ld (hl),a
        ld a,(SCREEN)
        xor a
        out (OUTPUT),a
        ld a,(LOOKS+2*WIDTH)
        ld hl,LOOKS
        sub (hl)
        ld (hl),PLAIN
        ld hl,t_latch
        push af
        call print
        pop af
        call verdict
        call newline
        ld a,'T'
        ld (SCREEN),a

; ---- the graphics, in both kinds, with the blinking off and on ----
        ld hl,DRAWING
        ld bc,$3000
.draw:  ld a,l
        and h
        ld (hl),a
        inc hl
        dec bc
        ld a,b
        or c
        jr nz,.draw
        ld hl,modes
        ld b,modes_end-modes
.mode:  ld a,(hl)
        out (OUTPUT),a
        inc hl
        ld c,8
.wait:  call picture
        dec c
        jr nz,.wait
        djnz .mode

; ---- the line to the main board: 19200 baud ----
        ld a,VECTORS/256
        ld i,a
        im 2
        ld hl,keyed
        ld (VECTORS+6),hl
        xor a
        out (CTC),a
        ld a,$57
        out (CTC),a
        ld a,1
        out (CTC),a
        ld a,$D7                ; the light pen
        out (CTC+3),a
        ld a,1
        out (CTC+3),a
        xor a
        out (SERIAL+1),a
        out (SERIAL+1),a
        out (SERIAL+1),a
        ld a,$40
        out (SERIAL+1),a
        ld a,$4E
        out (SERIAL+1),a
        ld a,$37
        out (SERIAL+1),a
        ei
.loop:  call take
        in a,(OUTPUT)
        and $20
        ld hl,VARS+3
        cp (hl)
        ld (hl),a
        jr z,.loop
        or a
        jr z,.loop
        ld a,$17                ; a picture has ended: nothing more, please, until this is done
        out (SERIAL+1),a
        ld b,40                 ; one can have come and another be on its way
.last:  push bc
        call take
        pop bc
        djnz .last
        ld hl,HELD
        ld b,KEYS
.held:  ld a,(hl)
        or a
        jr z,.up
        dec (hl)
.up:    inc hl
        djnz .held
        ld a,$37
        out (SERIAL+1),a
        jr .loop

; what the main board has sent, if anything
take:   in a,(SERIAL+1)
        and 2
        ret z
        in a,(SERIAL)
        cp 13
        ret z
        jp putc

; A key that is down has stopped the light pen: its place is an eighth of the address.
keyed:  push af
        push hl
        push de
        ld a,16
        out (CRTC),a
        in a,(CRTC+1)
        ld h,a
        ld a,17
        out (CRTC),a
        in a,(CRTC+1)
        ld l,a
        add hl,hl
        add hl,hl
        add hl,hl
        add hl,hl
        add hl,hl
        ld e,h
        ld d,HELD/256
        ld a,(de)
        or a
        ld a,3
        ld (de),a
        jr nz,.known
.send:  in a,(SERIAL+1)
        rra
        jr nc,.send
        ld a,e
        out (SERIAL),a
.known: pop de
        pop hl
        pop af
        ei
        reti

; the picture's next end
picture:
        in a,(OUTPUT)
        and $20
        jr nz,picture
.end:   in a,(OUTPUT)
        and $20
        jr z,.end
        ret

newline: ld a,10
        jp putc

shape:  db $61,$50,$51,$0E,$18,$0B,$18,$18,$00,$0B,$20,$0B,$00,$00,$00,$00
looks:  db $0C,$09,$1D,$05,$15,$0F,$08,$19,0 ; underlined, inverse, bold, dark, half, blinking, both, bold inverse
modes:  db $01,$03,$81,$80,$04
modes_end:
t_title: db "TEST ROM - P2000C",10,"TERMINAL RAM ",0
t_looks: db "UNDERLIN"
        db "INVERSE "
        db "BOLD    "
        db "DARK    "
        db "HALF    "
        db "BLINKING"
        db "BOTH    "
        db "BRIGHT  ",10,0
t_latch: db "LATCH ",0
        include "../common/z80_ram_test.asm"
        include "../common/z80_print.asm"
        include "../common/z80_cells.asm"
        ds $2000-$,$FF

; ---- the character ROM: 256 characters of 16 lines, of which 12 show; the first dot is bit 0, and a lit one is 0 ----
        ds $200,$FF
        font 16, mirror, inverse
        ds $A00,$FF
