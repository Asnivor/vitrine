; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Specialist MX. The ROM hides the RAM below C000, so that it copies itself to the RAM above
; and goes on there.
        cpu z80
PPI     equ $FFE0
USER    equ $FFE4
DISK    equ $FFE8
TIMER   equ $FFEC
COLOUR  equ $FFF8
RAM_PAGE equ $FFFC
DISK_PAGE equ $FFFD             ; the RAM disk, whose 64K the byte written picks
COMMON  equ $FFC0               ; 32 bytes that every page has
PEEK    equ COMMON
POKE    equ COMMON+8
        org $C000               ; the ROM's first byte: until the jump this runs at 0
        ld hl,0
        ld de,$C000
.copy:  ld a,(hl)
        ld (de),a
        inc hl
        inc de
        ld a,h
        cp $08
        jp nz,.copy-$C000
        jp .here
.here:  ld (RAM_PAGE),a
        ld a,$F0
        ld (COLOUR),a
        include "text.asm"

title:  db "VITRINE TEST ROM - SPECIALIST MX",0

extra:  call say
        db 0,5,"UPPER RAM ",0
        ld h,$C8
        ld b,$FF
        call region
        call verdict

        call say
        db 0,6,"RAM DISK: ",0
        ld hl,common
        ld de,COMMON
        ld b,16
.common: ld a,(hl)
        ld (de),a
        inc hl
        inc de
        dec b
        jp nz,.common
        ld hl,$1234
        ld c,8                  ; each 64K keeps its own number if it is really there
.mark:  dec c
        ld a,c
        call POKE
        ld a,c
        or a
        jp nz,.mark
.count: ld a,c
        call PEEK
        cp c
        jp nz,.counted
        inc c
        ld a,c
        cp 8
        jp nz,.count
.counted:
        ld a,c
        call hex
        call say
        db 13,6,"BANKS ",0
        ld hl,0                 ; a byte in every page of the first
.fill:  ld a,h
        cpl
        ld c,a
        xor a
        call POKE
        inc l
        inc h
        ld a,h
        cp $FF                  ; the devices are in every page
        jp nz,.fill
        ld hl,0
        ld d,h
.check: xor a
        call PEEK
        cpl
        xor h
        or d
        ld d,a
        inc l
        inc h
        ld a,h
        cp $FF
        jp nz,.check
        ld a,d
        or a
        call verdict

        call say
        db 0,7,"DISK CONTROLLER ",0
        ld a,$A5
        ld (DISK+1),a
        ld a,$5A
        ld (DISK+2),a
        ld a,(DISK+1)
        ld b,a
        ld a,(DISK+2)
        add a,b
        inc a
        call verdict

        call say
        db 0,8,"TIMER ",0
        ld a,$20                ; the speaker's bit lets it through
        ld (PPI+2),a
        ld hl,TIMER+3
        ld (hl),$36
        ld (hl),$76
        ld (hl),$B6
        ld bc,4545              ; A, C sharp and E
        ld de,TIMER
        call pitch
        ld bc,3608
        call pitch
        ld bc,3034
        call pitch
        ld (hl),$00             ; the first channel's count, twice
        ld a,(TIMER)
        ld c,a
        ld a,(TIMER)
        ld b,a
        push bc
        ld bc,0
.wait:  dec bc
        ld a,b
        or c
        jp nz,.wait
        ld (hl),$00
        ld a,(TIMER)
        ld c,a
        ld a,(TIMER)
        ld b,a
        pop de
        ld (hl),$30             ; mode 0 without a count: silence
        ld (hl),$70
        ld (hl),$B0
        xor a
        ld (PPI+2),a
        ld a,b                  ; it has moved, and is in its range
        cp hi(4545)+1
        jp nc,.stuck
        cp d
        jp nz,.moves
        ld a,c
        cp e
        jp nz,.moves
.stuck: or 1
        jp verdict
.moves: xor a
        jp verdict

pitch:  ld a,c
        ld (de),a
        ld a,b
        ld (de),a
        inc de
        ret

; what is copied to where every page has it: A = the bank, HL = the address, A or C = the byte
common: ld (DISK_PAGE),a
        ld a,(hl)
        ld (RAM_PAGE),a
        ret
        ld (DISK_PAGE),a
        ld (hl),c
        ld (RAM_PAGE),a
        ret

; the sixteen inks on the sixteen papers
bars:   ld c,48
        ld d,0
.column: ld a,d
        ld (COLOUR),a
        add a,$15
        ld d,a
        call stripe
        dec c
        jp nz,.column
        ld a,$F0
        ld (COLOUR),a
        ret
