; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Specialist, the Specialist M and the Lik: 12K, of which the first 2K are enough. A colour
; board takes its ink from three bits of port C with each byte that is written to the picture.
        cpu z80
PPI     equ $F800
USER    equ $F000
        org $C000
        jp start                ; the ROM is everywhere until the first read from here
start:
        include "text.asm"

title:  db "VITRINE TEST ROM - SPECIALIST",0

extra:  ret

; the eight inks, six columns of each
bars:   ld de,inks
.ink:   ld a,(de)
        ld (PPI+2),a
        ld c,6
.column: call stripe
        dec c
        jp nz,.column
        inc de
        ld a,e
        cp lo(inks_end)
        jp nz,.ink
        xor a
        ld (PPI+2),a
        ret
inks:   db $00,$10,$40,$50,$80,$90,$C0,$D0
inks_end:
