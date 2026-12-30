; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Nascom 2 as it was for CP/M, with the ROM, the screen and the monitor's memory at the top. It
; tests all of the RAM below them, tries the disk controller without a disk, and, if there is one, the Advanced Video Card:
; its three planes, then a picture of its own with eight colours and the finer dots.
        cpu z80
KEYBOARD equ 0
SCREEN  equ $F800
VARS    equ $FC00
key_wanted equ VARS+32
REPORT  equ $FC40
STACK   equ $FFF0
KEYLINES equ 8
FDC     equ $E0
SELECT  equ $E4
SIGNALS equ $E5
CRTC    equ $B0
CARD    equ $B2
PLANES  equ $8000
PLANES_END equ $C000
STRIPES equ $A000
STRIPES_END equ $A800

        org $F000
        ld d,$00
        ld c,$F0
        ld ix,tested
        jp ram_test
tested: ld sp,STACK
        ld a,e
        push af
        ld hl,REPORT
        ld (RPTR),hl
        ld hl,0
        ld (CURSOR),hl
        ld (FAULTS),hl
        ld hl,SCREEN
.clear: ld (hl),' '
        inc hl
        ld a,h
        cp VARS>>8
        jr nz,.clear
        ld hl,t_title
        call print
        pop af
        or a
        call verdict

        ld hl,t_disks
        call print
        ld a,$51                ; the first drive, its motor, one density
        out (SELECT),a
        in a,(SELECT)
        cp $51
        call verdict
        ld a,' '
        call putc
        ld c,FDC
        call wd_test
        ld a,' '
        call putc
        in a,(SIGNALS)          ; it has done, and no disk is in
        call hex

        ld hl,t_card
        call print
        ld hl,PLANES            ; is it there?
        ld a,$81
        out (CARD),a
        ld (hl),$5A
        ld a,$80
        out (CARD),a
        ld (hl),$A5
        ld a,$81
        out (CARD),a
        ld a,(hl)
        cp $5A
        jr z,.card
        ld a,$80
        out (CARD),a
        ld hl,t_none
        call print
        jp done

.card:  ld bc,$0381             ; each plane gets its own sum of the address
.plane: ld a,c
        out (CARD),a
        ld hl,PLANES
.fill:  ld a,h
        add a,l
        add a,c
        ld (hl),a
        inc hl
        ld a,h
        cp PLANES_END>>8
        jr nz,.fill
        ld a,c                  ; 81, 82, 84
        and 7
        add a,a
        or $80
        ld c,a
        djnz .plane
        ld bc,$0381
        ld e,0
.check: ld a,c
        out (CARD),a
        ld hl,PLANES
.look:  ld a,h
        add a,l
        add a,c
        cp (hl)
        jr z,.same
        inc e
.same:  inc hl
        ld a,h
        cp PLANES_END>>8
        jr nz,.look
        ld a,c
        and 7
        add a,a
        or $80
        ld c,a
        djnz .check
        ld a,e
        or a
        call verdict

        ld bc,$0381             ; bars: each plane's are twice as wide as the last one's
        ld d,$04
.bars:  ld a,c
        out (CARD),a
        ld hl,PLANES
.bar:   ld a,l
        and d
        jr z,.dark
        ld a,$FF
.dark:  ld (hl),a
        inc hl
        ld a,h
        cp PLANES_END>>8
        jr nz,.bar
        ld a,c
        and 7
        add a,a
        or $80
        ld c,a
        rlc d
        djnz .bars
        ld a,$82                ; half way down, stripes a dot wide in green
        out (CARD),a
        ld hl,STRIPES
.dots:  ld (hl),$55
        inc hl
        ld a,h
        cp STRIPES_END>>8
        jr nz,.dots
        ld hl,registers
        ld b,0
.crtc:  ld a,b
        out (CRTC),a
        ld a,(hl)
        out (CRTC+1),a
        inc hl
        inc b
        ld a,b
        cp registers_end-registers
        jr nz,.crtc
        ld a,$80
        out (CARD),a

done:   ld hl,plain_keys
        ld de,key_wanted
        ld bc,KEYLINES
        ldir
        ld hl,t_done
        call print
        call keys_look
        ld b,0                  ; a while, or the card's picture would never be shown with the text's gone
.wait:  push bc
        call keys_look
        pop bc
        djnz .wait
        ld a,$70                ; the card's own picture, in all three colours
        out (CARD),a
        ld b,0
.show:  push bc
        call keys_look
        pop bc
        djnz .show
        ld a,$78                ; and in the finer dots
        out (CARD),a
.look:  call keys_look
        jr .look

; The card shows 96 characters of the 128 in a row, whose addresses begin 128 apart. 311 lines of 130 characters, 64 rows of 4 lines shown; its sync at 110, 9 long, and at row 68
registers: db 129,128,110,9,76,3,64,68,0,3,0,0,0,0
registers_end:

        include "screen.asm"

t_title: db "TEST ROM - NASCOM CP/M",13,"RAM ",0
t_disks: db ", DISKS ",0
t_card: db 13,"CARD ",0
t_none: db "NONE",0
t_done: db 13,"DONE",0
plain_keys: db $37,$7F,$7F,$7F,$7F,$3F,$3F,$3F

        include "../common/z80_wd.asm"
        include "../common/z80_ram_test.asm"
        include "../common/z80_report.asm"
