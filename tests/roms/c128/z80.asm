; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The Z80's part of the C128's test ROM: 4K in the KERNAL's chip, which the Z80 sees at 0000 and starts in. It tries 8K of
; RAM and gives the machine to the 8502; woken by it again, it counts its loops between two frames of the VIC. What it
; finds is at 1FF0: 0 for good memory, then the loops.
        cpu z80
MODE    equ $D505               ; the MMU's: bit 0 is the 8502
VIC     equ $D000
RESULT  equ $1FF0
        org 0
        di
        ld sp,$1FF0
        ld hl,$2000
.fill:  ld a,l
        xor h
        ld (hl),a
        inc hl
        bit 6,h
        jr z,.fill
        ld hl,$2000
        ld e,0
.check: ld a,l
        xor h
        cp (hl)
        jr z,.right
        ld e,1
.right: cpl
        ld (hl),a
        cp (hl)
        jr z,.other
        ld e,1
.other: inc hl
        bit 6,h
        jr z,.check
        ld a,e
        ld (RESULT),a
.away:  ld bc,MODE
        ld a,1
        out (c),a
        ld bc,VIC+$11           ; it goes on here
        ld hl,0
.high:  in a,(c)
        rlca
        jr nc,.high
.low:   in a,(c)
        rlca
        jr c,.low
.count: inc hl
        in a,(c)
        rlca
        jr nc,.count
.count2: inc hl
        in a,(c)
        rlca
        jr c,.count2
        ld (RESULT+1),hl
        jr .away
