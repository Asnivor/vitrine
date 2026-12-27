; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the RX-78, 8K, and a cartridge in its slot. It tests the RAM with and without the expansion and the
; six planes; shows the planes' colours and layers; counts loops between two interrupts from each of their three sources;
; plays the SN76489A; and shows every key and both joysticks.
        cpu z80
PRINTER equ $E2
READ    equ $F1                 ; a plane, from 1
WRITTEN equ $F2                 ; a bit for each plane
INTER   equ $F3                 ; 0-1 the source, 6 low clears it, 7 enables
KEYS    equ $F4
COLOUR  equ $F5                 ; six of them
FRONT   equ $FB
PAPER   equ $FC
SHOWN   equ $FE
SOUND   equ $FF
VARS    equ $E800
REPORT  equ $E900
HELD    equ VARS+32
STACK   equ $EC00
DOTS    equ $EC00+$2C0
PITCH   equ 24
COLUMNS equ 24
ROWS    equ 23
LINES   equ 16
CART    equ $2000

        org $0000
        di
        im 1
        ld d,$B0
        ld c,$3C
        ld ix,tested
        jp ram_test

        org $0038
        push af
        push hl
        ld hl,TICKS
        inc (hl)
        in a,(INTER)
        and $BF
        out (INTER),a
        or $40
        out (INTER),a
        pop hl
        pop af
        ei
        ret

        org $0066
        retn

tested: ld a,e
        exx
        ld e,a
        exx
        ld hl,$6000             ; is there an expansion?
        ld (hl),$5A
        ld a,(hl)
        xor $5A
        exx
        ld d,a
        exx
        jr nz,.none
        ld d,$60
        ld c,$50
        ld ix,.more
        jp ram_test
.more:  ld a,e
        exx
        or e
        ld e,a
        exx
.none:  ld sp,STACK
        exx
        push de                 ; 0 if there is more, faults
        ld hl,REPORT
        ld (RPTR),hl
        call planes
        push af
        ld a,$01
        out (WRITTEN),a
        out (READ),a
        ld a,$3F
        out (SHOWN),a
        ld hl,colours
        ld b,8
        ld c,COLOUR
.colour:
        ld a,(hl)
        out (c),a
        inc hl
        inc c
        djnz .colour

        ld hl,t_title
        call print
        pop af
        pop de
        push af
        ld a,d
        or a
        ld hl,t_small
        jr nz,.size
        ld hl,t_large
.size:  call print
        ld a,e
        or a
        call verdict
        ld hl,t_planes
        call print
        pop af
        or a
        call verdict
        ld hl,t_cart
        call print
        ld a,(CART)
        cp 1
        ld hl,t_none
        jr nz,.cart
        ld hl,CART+1
.cart:  call print
        ld hl,t_loops
        call print
        ld a,$C1
        call start
        call count_loops
        ld hl,t_eighth
        call print
        ld a,$C2
        call start
        call count_ticks
        ld hl,t_keys
        call print
        ld a,$08                ; keys only: none is pressed
        call start
        ld bc,0
.quiet: djnz .quiet
        dec c
        jr nz,.quiet
        ld a,(TICKS)
        or a
        call verdict
        ld a,$C1
        call start
        ld hl,t_sound
        call print
        call sn_quiet
        call sn_play
        call pictures
        ld hl,t_done
        call print
        jp matrix

start:  di
        out (INTER),a
        or $C0
        out (INTER),a
        xor a
        ld (TICKS),a
        ei
        ret

; How many blankings, of 262 lines, a tick of eight takes: by a loop of 2838 T-states, 24 to a field
count_ticks:
        halt
        ld a,(TICKS)
        ld l,a
        ld h,0
.field: ld b,217
.pause: djnz .pause
        inc h
        ld a,(TICKS)
        cp l
        jr z,.field
        ld a,h
        jp hex

; Each plane, by itself: A = 0 if they are good
planes: ld d,1
        ld e,0
        ld c,1
.plane: ld a,d
        out (READ),a
        ld a,c
        out (WRITTEN),a
        ld hl,$EC00
.fill:  call .value
        ld (hl),a
        inc hl
        ld a,h
        or a
        jr nz,.fill
        sla c
        inc d
        ld a,d
        cp 7
        jr nz,.plane
        ld d,1
.again: ld a,d
        out (READ),a
        ld hl,$EC00
.check: call .value
        cp (hl)
        jr z,.good
        ld e,1
.good:  inc hl
        ld a,h
        or a
        jr nz,.check
        inc d
        ld a,d
        cp 7
        jr nz,.again
        ld a,$3F
        out (WRITTEN),a
        ld hl,$EC00
.clear: ld (hl),0
        inc hl
        ld a,h
        or a
        jr nz,.clear
        ld a,e
        ret
.value: ld a,h
        rlca
        rlca
        rlca
        xor l
        xor d
        ret

; Planes 2 to 6 have a bar each across the lines below, and long stripes down; the front layer changes
pictures:
        ld a,$02
        ld d,5
        ld hl,DOTS+PITCH*120
.bar:   out (WRITTEN),a
        push af
        push hl
        ld b,PITCH*8            ; its own eight lines
.across:
        ld (hl),$FF
        inc hl
        djnz .across
        pop hl
        push hl
        push de
        ld a,d                  ; and a column of three bytes through all forty
        add a,a
        add a,a
        ld e,a
        ld d,0
        ld hl,DOTS+PITCH*120-4
        add hl,de
        ld b,40
.down:  ld (hl),$0F
        inc hl
        ld (hl),$F0
        inc hl
        ld (hl),$55
        ld de,PITCH-2
        add hl,de
        djnz .down
        pop de
        pop hl
        ld bc,PITCH*8
        add hl,bc
        pop af
        add a,a
        dec d
        jr nz,.bar
        ld hl,.fronts
        ld c,5
.layer: ld a,(hl)
        out (FRONT),a
        inc hl
        ld a,(hl)
        out (SHOWN),a
        inc hl
        ld a,(hl)
        out (PAPER),a
        inc hl
        ld b,12
        call wait
        dec c
        jr nz,.layer
        ld a,1
        out (WRITTEN),a
        ret
.fronts:
        db $01,$3F,$04, $3F,$3F,$06, $0B,$3F,$44, $15,$2B,$40, $07,$3F,$04

pause:  push bc
        ld b,8
        call wait
        pop bc
        ret
sn_write:
        out (SOUND),a
        ret
readline:
        ld a,c
        or a
        cpl
        ret z
        ld a,c
        out (KEYS),a
        in a,(KEYS)
        cpl
        ret

colours: db $77,$11,$22,$73,$37,$66,$01,$04
t_title: db "VITRINE TESTS THE RX-78",13,0
t_small: db "RAM 15K ",0
t_large: db "RAM 35K ",0
t_planes: db 13,"PLANES ",0
t_cart: db 13,"CARTRIDGE ",0
t_none: db "NONE",0
t_loops: db 13,"LOOPS A TICK ",0
t_eighth: db 13,"EIGHTH TICKS ",0
t_keys: db 13,"QUIET KEYS ",0
t_sound: db 13,"SOUND",0
t_done: db " DONE",13,0
        include "../common/z80_ram_test.asm"
        include "../common/z80_report.asm"
        include "../common/z80_wait.asm"
        include "../common/z80_dots.asm"
        include "../common/z80_sn76489.asm"
        include "../common/z80_matrix.asm"
letters: font 8, mirror
; not used: every key is written by its line and bit
read_line equ readline
at_line equ readline
key_wanted equ HELD
KEYLINES equ LINES
