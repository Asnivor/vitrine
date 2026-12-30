; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The same for the KC compact, whose interrupts come from a counter in a CIO that has to be set up first (body.asm has what
; it does).
        cpu z80
        include body.asm

CIO     equ $EE00

start_interrupts:
        ld bc,CIO               ; reset, whatever it was at
        in a,(c)
        xor a
        out (c),a
        in a,(c)
        ld hl,.values
        ld d,.values_end-.values
.next:  ld a,(hl)
        inc hl
        out (c),a
        dec d
        jr nz,.next
        ret
.values: db $00,$01, $22                ; reset, and awake
        db $05,$02, $06,$0E             ; port C: the output in bit 0
        db $01,$10                      ; port C and the third counter
        db $1A,$00, $1B,26              ; which counts 26 lines
        db $1E,$FC, $0C,$04             ; over and over, from outside, started again by the picture
.values_end:

machine_test:
        ld hl,t_cio
        call print
        ld bc,CIO               ; what it counts can be read back
        in a,(c)
        ld a,$1B
        out (c),a
        in a,(c)
        cp 26
        jp verdict
key_wanted: db $E7,$E3,$FF,$FF,$FF,$FF,$FF,$FF,$FF,$FF,0      ; no F5 to F9
t_cio:  db 13,"CIO ",0
