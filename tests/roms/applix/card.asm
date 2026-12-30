; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our own program for the Applix's disk card, a Z80 with 72K of RAM and a 1772. It tests both, sends the 68000 the number of
; faults and then, for each byte that it's given, that byte the other way round.
        cpu z80
STATUS  equ $00                 ; bit 1 a byte has come, bit 2 ours has been taken
DRIVES  equ $08
DATA    equ $18
WD      equ $40
        org 0
        di
        ld c,0                  ; faults
        ld b,0                  ; which bank
.bank:  ld a,b
        out (DRIVES),a
        ld hl,$6000
        ld d,$5A
.fill:  ld a,h
        add a,l
        xor d
        ld (hl),a
        inc hl
        ld a,h
        or l
        jr nz,.fill
        ld hl,$6000
.check: ld a,h
        add a,l
        xor d
        cp (hl)
        jr z,.good
        inc c
.good:  cpl
        ld (hl),a
        cp (hl)
        jr z,.good2
        inc c
.good2: inc hl
        ld a,h
        or l
        jr nz,.check
        ld a,b                  ; and the other half's
        xor $40
        ld b,a
        jr nz,.bank
        ld sp,$8000
        ld a,b
        out (DRIVES),a
        ld ($FFFF),a
        ld a,$40
        out (DRIVES),a
        ld ($FFFF),a
        xor a
        out (DRIVES),a
        ld a,($FFFF)
        or a
        jr z,.apart
        inc c
.apart: ld a,$5A
        out (WD+1),a
        ld a,$C3
        out (WD+2),a
        ld b,0
.wait:  djnz .wait
        in a,(WD+1)
        cp $5A
        jr z,.track
        inc c
.track: in a,(WD+2)
        cp $C3
        jr z,.sector
        inc c
.sector: ld a,c
.send:  ld c,a
.taken: in a,(STATUS)
        bit 2,a
        jr z,.taken
        ld a,c
        out (DATA),a
.come:  in a,(STATUS)
        bit 1,a
        jr z,.come
        in a,(DATA)
        cpl
        jr .send
