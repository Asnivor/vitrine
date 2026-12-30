; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The ADAM's test ROMs: what is in the place of the ColecoVision's 8K, which the cartridge's reset key starts. It tests the
; 24K that a game has, looks for a cartridge, makes the picture green and writes what it found at $7000.
        cpu z80
        org 0
        di
        ld d,$20
        ld c,$60
        ld ix,.main
        jp ram_test
        org $0066
        push af
        in a,($A1)
        pop af
        retn
.main:  ld hl,words
        ld a,e
        or a
        jr z,.write
        ld hl,fault
.write: ld de,$7000
        ld bc,9
        ldir
        ld a,($8000)
        inc a                   ; nothing: all ones
        ld a,'0'
        jr z,.none
        inc a
.none:  ld (de),a
        ld a,$C2
        out ($A1),a
        ld a,$87
        out ($A1),a
        ld a,$80
        out ($A1),a
        out ($A1),a
        ld a,$80                ; and no picture on it
        out ($A1),a
        ld a,$81
        out ($A1),a
.end:   jr .end
words:  db "OS7 GOOD "
fault:  db "OS7 FAULT"
        include "../common/z80_ram_test.asm"
        org $1FFF
        db $0C                  ; DI's opposite
