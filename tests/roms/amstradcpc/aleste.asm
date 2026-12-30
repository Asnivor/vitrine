; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The same for the Aleste 520EX, with a test of its mapper, its 512K and its clock (body.asm has the rest).
        cpu z80
        include body.asm

EXTEND  equ $FABF               ; bit 2 the mapper, 3 the picture, 5 the clock
MAPPER  equ $7C00               ; the first of its four registers, 256 apart

start_interrupts:
        ld bc,EXTEND
        ld a,$08
        out (c),a
        ret

machine_test:
        ld hl,t_mapper
        call print
        di
        ld bc,MAPPER            ; the registers as the pages are now
        ld a,$C0
.now:   out (c),a
        inc b
        inc a
        cp $C4
        jr nz,.now
        ld bc,EXTEND
        ld a,$0C
        out (c),a
        ld e,31                 ; every page its number, in the second quarter
.mark:  ld a,e
        or $C0
        ld bc,MAPPER+$100
        out (c),a
        ld a,e
        ld ($7FF7),a
        dec e
        bit 7,e
        jr z,.mark
        ld de,$0000             ; D how many still have it
.look:  ld a,e
        or $C0
        ld bc,MAPPER+$100
        out (c),a
        in a,(c)
        and $1F
        cp e
        jr nz,.next
        ld a,($7FF7)
        cp e
        jr nz,.next
        inc d
.next:  inc e
        ld a,e
        cp 32
        jr nz,.look
        ld bc,MAPPER+$100
        ld a,$C1
        out (c),a
        ld bc,EXTEND
        ld a,$08
        out (c),a
        ld bc,GATE+$C0
        out (c),c
        ei
        ld a,d
        call hex
        ld hl,t_clock
        call print
        di                      ; a byte of the clock's memory
        ld bc,EXTEND
        ld a,$28
        out (c),a
        ld e,$40
        ld a,$96
        call clock_write
        ld e,$41
        ld a,$69
        call clock_write
        ld e,$40
        call clock_read
        push af
        ld bc,EXTEND
        ld a,$08
        out (c),a
        ei
        pop af
        cp $96
        jp verdict

clock_address:                  ; E: the strobe falls with the address there
        ld b,PPIA>>8
        out (c),e
        ld bc,PPIC+2
        out (c),c
        ld bc,PPIC
        out (c),c
        ret
clock_write:
        push af
        call clock_address
        pop af
        ld b,PPIA>>8
        out (c),a
        ld bc,PPIC+4
        out (c),c
        ld bc,PPIC
        out (c),c
        ret
clock_read:
        call clock_address
        ld bc,PPISET+$92
        out (c),c
        ld bc,PPIC+5
        out (c),c
        ld b,PPIA>>8
        in a,(c)
        ld bc,PPIC
        out (c),c
        ld bc,PPISET+$82
        out (c),c
        ret
key_wanted: db $FF,$FF,$FF,$FF,$FF,$FF,$FF,$FF,$FF,$FF,$FF
t_mapper: db 13,"PAGES ",0
t_clock: db ", CLOCK ",0
