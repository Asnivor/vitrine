; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The Z80's part of the C128's test ROM: 4K in the KERNAL's chip, which the Z80 sees at 0000 and starts in. It tries 8K of
; RAM, its ways to the chips and to the RAM under its ROM, and gives the machine to the 8502; woken by it again, it counts its loops between two frames of the VIC. What it
; finds is at 1FF0: 0 for good memory, then the loops.
        cpu z80
MODE    equ $D505               ; the MMU's: bit 0 is the 8502
VIC     equ $D000
COLOUR  equ $D800
CONFIG  equ $FF00               ; the MMU's: bit 0 takes the chips out of the memory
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
        ld a,1                  ; the chips out of its memory: its ports have them still
        ld (CONFIG),a
        ld bc,VIC+$20
        ld a,5
        out (c),a
        in a,(c)
        and $0F
        cp 5
        jr z,.port
        ld e,1
.port:  xor a
        ld (CONFIG),a
        ld a,$A5                ; what it writes over its ROM is in the RAM, where a port reads it
        ld ($0800),a
        ld bc,$0800
        in a,(c)
        cp $A5
        jr z,.under
        ld e,1
.under: xor a
        ld ($0800),a
        ld bc,COLOUR            ; the colours are at 1000 in its memory
        ld a,9
        out (c),a
        ld a,($1000)
        and $0F
        cp 9
        jr z,.done
        ld e,1
.done:  ld a,e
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
